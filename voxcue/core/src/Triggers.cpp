// VoxCue — few-shot beatbox triggers.
//
// Pipeline (per sample, real-time safe):
//   1. Onset detector: broadband + high-passed (~3 kHz, 12 dB/oct) power envelopes, each with a fast (1.5 ms)
//      and slow (50 ms) one-pole follower. Onset when fast > ratio * slow (ratio from sensitivity) and
//      fast > gate. Re-arms only after minIntervalMs AND the fast envelope fell 10 dB below its peak (or below gate).
//   2. Feature window: 2 ms of pre-onset audio + settings.windowMs (8..25 ms) after the onset, captured from a
//      ring buffer. The decision is made when the window completes, i.e. latencySamples() = windowMs after onset.
//      FFT tables are precomputed in prepare() for every FFT size the allowed window range needs, so changing
//      windowMs at run time does not allocate. The FFT size is the next power of two above the window, which
//      keeps features at 19.3 ms bit-identical to format-version-1 examples.
//   3. Features (17 dims): MFCC c1..c12 from a 24-band log-mel spectrum (own radix-2 FFT), log2 spectral centroid,
//      zero-crossing rate (kHz), and log10 energy fractions of the three post-onset sub-windows (attack/decay shape).
//   4. Classifier: per-feature standardisation using stats from all usable training examples (mean; pooled
//      within-slot std shrunk towards the global std), recomputed whenever the training data changes (detected by
//      checksum); distance-weighted k-NN (k = 3). Similarity = exp(-ln2 (d/d0)^2), d0 = 3.2, with d = RMS
//      standardised distance to the nearest example of the winning slot.
//   5. MIDI: note-on at the decision sample, note-off after noteLengthMs (scheduled across blocks).
//
// Window length vs. training data: features (spectrum of the window, energy thirds) depend on the window length,
// so examples are NOT window-length robust. Each slot stores the window it was trained with (trainedWindowMs);
// slots whose window differs by more than 0.25 ms from the current one are left out of the model and report
// needsRetrain(). Recording into such a slot discards the old examples first. Reusing mismatched examples "best
// effort" was measured on the synthetic 3-sound test (3 x 60 hits) and is unreliable: trained 19.3 -> played 12 ms
// 90.6 %, 8 -> 25 ms 79.4 %, 25 -> 8 ms and 12 -> 8 ms 100 %; hence the explicit retrain requirement.
//
// Accuracy vs. window length (synthetic 3-sound test, 5 training hits per sound, 48 kHz):
//   window ms       8     9     10    12    19.3  25
//   3 x 60 hits   100%   -    99.4% 100%  100%  99.4%    (test_triggers, testWindowAccuracy)
//   12 x 60 hits  99.4% 99.3% 99.2% 99.3% 99.6%   -      (offline sweep, worst trial 58/60)
//   The synthetic sounds are separable at every window, so the default is the smallest allowed window that keeps
//   >= 95 %: 8 ms (latency 8 ms + < 1 ms onset-detector delay, down from 19.3 ms). Longer windows remain available
//   for sounds that only differ later in their decay.
//
// Sensitivity (F39) shapes both the onset threshold and the velocity curve:
//   onset ratio (fast/slow power) = 3 + 12 (1 - s) dB
//   u = (hitPeakDb - gateDb) / (-3 dB - gateDb), clamped 0..1
//   vel = vMin + (127 - vMin) * u^gamma,  gamma = 2^(2s - 1)  (0.5 .. 2)
//   vMin = 100 - 160 s for s <= 0.5 (100 .. 20), 20 - 38 (s - 0.5) above (20 .. 1)
//   s = 0.5 reproduces the previous linear 20..127 mapping. Low s: compressed, consistent velocity (100..127,
//   quiet hits lifted); high s: full 1..127 range with an expanding curve (more nuance for soft hits).
//
// Training feedback (F35/F40), recomputed only when the training data / enabled flags / window change:
//   consistency(s): examples standardised by fixed per-feature reference spreads (kRefSpread, ~1.8 x the spread of
//     the synthetic test sounds that vary +-6 dB in level and +-10 % in pitch); D = RMS over dims of the unbiased
//     within-slot std; consistency = exp(-ln2 (D / 1)^2). Fixed scales make the value comparable across sessions
//     and meaningful with only one trained slot.
//   confusion(a,b): in the classifier's own standardised space, leave-one-out soft nearest neighbour: for each
//     example x of slot a, P(t|x) ~ exp(-d_t^2 / (2 tau^2)) over slots t (d_t = RMS distance to the nearest other
//     example of t, tau = 0.5); confusion(a,b) = mean_{x in a} P(b|x) + mean_{x in b} P(a|x), clamped to 1 (two slots trained
//     with the same sound give ~1, well separated sounds ~0).
//
// Ignore sung syllables (TriggerSettings::ignoreSung, round 4). With pitch and triggers on together, every sung
// syllable is an onset: "s"/"t"/"d" consonants classify as the hat and voiced vowel onsets as the kick (realism
// test: 18 triggers on 16 sung notes). Rule:
//   sung context = a pitch-tracker estimate within the last kSungHoldMs (300 ms) ended kSungHist (45) consecutive
//                  hops (~120 ms) that were all confident (>= 0.85), in 70..1100 Hz (below the 47..63 Hz of lip-kick
//                  bodies), within 1 semitone and within 6 dB of each other. 120 ms (not 43 ms, tried first) so a
//                  short tonal beatbox sound (a 100 ms beep or hum, test_triggers testMinMatch) is not "singing". The estimates come from the Engine's
//                  pitch tracker when pitch is on, else from an internal PitchTracker set to 70..1100 Hz (triggers alone:
//                  0.75 -> ~8 ms of CPU per second of audio; shared at no cost when pitch is on).
//   percussive     = fast/slow HF power ratio >= 10 dB within 1 ms of the onset AND window peak >= sung window
//                    RMS + 12 dB (sung consonants and vowel onsets measured -7..+7 dB).
//   An onset in a sung context that is not percussive is ignored (counted in sungSuppressed()); training is never
//   affected. Measured (tests/test_realism.cpp): 18 -> 2 triggers on 16 sung notes (the two left are the first
//   syllable of the phrase, before any sung context exists); beatbox accuracy unchanged in every scenario (no
//   stable sung tone there). Trade-off: a normal-level hit less than ~300 ms after a sustained sung note is also
//   ignored (see the "hits after singing" realism scenario); a steady tonal background (organ pad, feedback) in
//   70..1100 Hz would mute triggers, so ignoreSung can be switched off.
#include "vox/Triggers.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <limits>
#include <locale>
#include <sstream>

namespace vox {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr int kMelBands = 24;
constexpr int kNumMfcc = 12;               // c1..c12 (c0 = level, dropped)
constexpr int kFeatDim = kNumMfcc + 1 + 1 + 3;
constexpr int kMaxExamplesPerSlot = kMaxTriggerExamples;
constexpr int kMaxModel = kMaxTriggerSlots * kMaxExamplesPerSlot;
constexpr int kMaxPending = 64;
constexpr int kKnn = 3;
// Release of the slow onset envelope. It rises with 50 ms but falls faster, so that a soft hit shortly after a much
// louder one (accent -> ghost note, 30+ dB apart) is not masked by the loud hit's slowly decaying envelope
// (tests/test_realism.cpp, level -18/0/+18 dB: with a symmetric 50 ms follower every -18 dB hit was missed).
constexpr float kSlowFallMs = 20.0f;
constexpr float kSimScale = 3.2f;          // d0: RMS distance (in within-slot std units) at which similarity = 0.5
constexpr float kWindowTolMs = 0.25f;      // examples recorded within this of the current window are compatible
constexpr double kConfTau = 0.5;           // confusion soft-NN temperature (RMS standardised distance)
// ignoreSung (see the header comment)
constexpr int kSungHist = 45;              // pitch hops (~120 ms) that must all be stable
constexpr float kSungMinConf = 0.85f, kSungMinHz = 70.0f, kSungMaxHz = 1100.0f;
constexpr float kSungMaxSpreadSemis = 1.0f, kSungMaxLevelSpreadDb = 6.0f;
constexpr float kSungHoldMs = 300.0f;
constexpr float kPercHfRatio = 10.0f;      // fast/slow HF power ratio (10 dB) within 1 ms of the onset
constexpr float kPercOverVoiceDb = 12.0f;  // window peak above the sung window RMS
constexpr const char* kMagic = "VOXTRIG";
constexpr int kFormatVersion = 2;

// Reference within-sound spreads per feature for consistency(): MFCC c1..c12, centroid (oct), ZCR (kHz), 3 x log10 E.
constexpr float kRefSpread[kFeatDim] = {1.0f, 1.6f, 1.0f, 1.35f, 1.0f, 1.0f, 1.15f, 0.65f, 0.75f, 0.95f, 0.7f, 0.65f,
                                        0.3f, 1.25f, 0.06f, 0.08f, 0.15f};

inline float effectiveWindowMs(float ms) {
    if (!std::isfinite(ms)) return kTriggerDefaultWindowMs;
    return std::min(kTriggerWindowMaxMs, std::max(kTriggerWindowMinMs, ms));
}
inline bool windowCompatible(float trainedMs, float currentMs) { return std::fabs(trainedMs - currentMs) <= kWindowTolMs; }

struct DetParams {
    float aFast = 0, aSlow = 0, aSlowFall = 0, aHp = 0;
    float ratio = 8, gatePow = 1e-5f;
    int minInterval = 0;
};

struct DetState {
    float xPrev = 0, h1 = 0, h2 = 0;
    float fB = 0, sB = 0, fH = 0, sH = 0;
    float peakB = 0, peakH = 0;
    bool armed = true;
    int sinceOnset = std::numeric_limits<int>::max() / 2;
};

inline float flushTiny(float v) { return v < 1e-20f ? 0.0f : v; }

// DC blocker (10 Hz one-pole high-pass) in front of the onset detector. A DC offset (cheap interfaces, bad cables)
// otherwise raises the broadband slow envelope and masks onsets. The state is seeded with the first sample after reset,
// so an offset that is present from the start does not produce a step transient (= false trigger). The feature window
// itself is not filtered (examples stay compatible); computeFeatures() removes the pre-onset mean instead.
struct DcBlock {
    float r = 0.9987f, x1 = 0.f, y1 = 0.f;
    bool init = false;
    void setRate(double sr) { r = float(std::exp(-2.0 * kPi * 10.0 / sr)); }
    float run(float x) {
        if (!init) { x1 = x; init = true; }
        const float y = x - x1 + r * y1;
        x1 = x;
        y1 = std::fabs(y) < 1e-20f ? 0.f : y;
        return y1;
    }
};

// Returns true at the onset sample.
inline bool detStep(const DetParams& p, DetState& s, float x) {
    const float h1 = p.aHp * (s.h1 + x - s.xPrev);
    const float h2 = p.aHp * (s.h2 + h1 - s.h1);
    s.xPrev = x; s.h1 = h1; s.h2 = h2;
    const float pb = x * x, ph = h2 * h2;
    s.fB = flushTiny(s.fB + p.aFast * (pb - s.fB));
    s.sB = flushTiny(s.sB + (pb > s.sB ? p.aSlow : p.aSlowFall) * (pb - s.sB));
    s.fH = flushTiny(s.fH + p.aFast * (ph - s.fH));
    s.sH = flushTiny(s.sH + (ph > s.sH ? p.aSlow : p.aSlowFall) * (ph - s.sH));
    if (s.sinceOnset < std::numeric_limits<int>::max() / 2) ++s.sinceOnset;

    if (!s.armed) {
        s.peakB = std::max(s.peakB, s.fB);
        s.peakH = std::max(s.peakH, s.fH);
        const bool fallen = (s.fB < 0.1f * s.peakB || s.fB < p.gatePow) && (s.fH < 0.1f * s.peakH || s.fH < p.gatePow);
        if (s.sinceOnset >= p.minInterval && fallen) s.armed = true;
        return false;
    }
    const bool onB = s.fB > p.gatePow && s.fB > p.ratio * s.sB;
    const bool onH = s.fH > p.gatePow && s.fH > p.ratio * s.sH;
    if (onB || onH) {
        s.armed = false;
        s.sinceOnset = 0;
        s.peakB = s.fB; s.peakH = s.fH;
        return true;
    }
    return false;
}

struct Scratch {
    std::vector<float> re, im, pw, mel;
    void resize(int n) { re.assign(size_t(n), 0.f); im.assign(size_t(n), 0.f); pw.assign(size_t(n / 2 + 1), 0.f); mel.assign(kMelBands, 0.f); }
};

struct MelBand { int start = 0; std::vector<float> w; };

// Everything that depends on the FFT size.
struct FftTab {
    int n = 0, log = 0;
    std::vector<float> cosT, sinT, binHz;
    std::vector<int> bitrev;
    std::vector<MelBand> mel;

    void build(int log2n, double sr) {
        log = log2n; n = 1 << log2n;
        cosT.resize(size_t(n / 2)); sinT.resize(size_t(n / 2));
        for (int i = 0; i < n / 2; ++i) { cosT[size_t(i)] = float(std::cos(2 * kPi * i / n)); sinT[size_t(i)] = float(-std::sin(2 * kPi * i / n)); }
        bitrev.resize(size_t(n));
        for (int i = 0; i < n; ++i) {
            int r = 0;
            for (int b = 0; b < log; ++b) if (i & (1 << b)) r |= 1 << (log - 1 - b);
            bitrev[size_t(i)] = r;
        }
        const int nb = n / 2 + 1;
        binHz.resize(size_t(nb));
        for (int k = 0; k < nb; ++k) binHz[size_t(k)] = float(k * sr / n);

        auto hz2mel = [](double f) { return 2595.0 * std::log10(1.0 + f / 700.0); };
        auto mel2hz = [](double m) { return 700.0 * (std::pow(10.0, m / 2595.0) - 1.0); };
        const double fmin = 60.0, fmax = std::min(16000.0, 0.48 * sr);
        double edges[kMelBands + 2];
        for (int i = 0; i < kMelBands + 2; ++i) edges[i] = mel2hz(hz2mel(fmin) + (hz2mel(fmax) - hz2mel(fmin)) * i / (kMelBands + 1));
        mel.assign(kMelBands, MelBand{});
        const double binW = sr / n;
        for (int b = 0; b < kMelBands; ++b) {
            const double lo = edges[b], c = edges[b + 1], hi = edges[b + 2];
            int k0 = std::max(0, int(std::ceil(lo / binW)));
            int k1 = std::min(nb - 1, int(std::floor(hi / binW)));
            MelBand& mb = mel[size_t(b)];
            mb.start = k0;
            mb.w.clear();
            for (int k = k0; k <= k1; ++k) {
                const double f = k * binW;
                double w = f <= c ? (f - lo) / std::max(1e-9, c - lo) : (hi - f) / std::max(1e-9, hi - c);
                mb.w.push_back(float(std::max(0.0, w)));
            }
            if (mb.w.empty()) { // band narrower than a bin: use nearest bin
                mb.start = std::min(nb - 1, int(std::lround(c / binW)));
                mb.w.push_back(1.f);
            }
        }
    }
};

void makeTaper(float* t, int win, double sr) {
    // Tukey-like taper: 0.5 ms raised-cosine ramps at both ends
    for (int i = 0; i < win; ++i) t[i] = 1.f;
    const int ramp = std::max(1, int(0.0005 * sr));
    for (int i = 0; i < ramp && i < win / 2; ++i) {
        const float g = float(0.5 - 0.5 * std::cos(kPi * (i + 0.5) / ramp));
        t[i] = g; t[win - 1 - i] = g;
    }
}

struct Pending { bool active = false; int note = 0, ch = 10; int64_t due = 0; };

// Tracks whether the input is a stable sung tone, from pitch-tracker estimates (allocation-free).
struct SungTracker {
    float hz[kSungHist] = {}, db[kSungHist] = {};
    int n = 0, pos = 0;
    int64_t lastStable = std::numeric_limits<int64_t>::min() / 2;   // absolute sample of the last stable estimate
    float levelDb = -120.f;                                           // window RMS (dB) at that estimate
    void clear() { *this = SungTracker{}; }
    void add(const PitchTracker::Estimate& e, int64_t absPos) {
        const bool ok = e.hz >= kSungMinHz && e.hz <= kSungMaxHz && e.confidence >= kSungMinConf;
        if (!ok) { n = 0; pos = 0; return; }
        hz[pos] = 12.f * std::log2(e.hz / 440.f); db[pos] = e.rmsDb;
        pos = (pos + 1) % kSungHist;
        n = std::min(n + 1, kSungHist);
        if (n < kSungHist) return;
        float lo = hz[0], hi = hz[0], dlo = db[0], dhi = db[0];
        for (int k = 1; k < kSungHist; ++k) { lo = std::min(lo, hz[k]); hi = std::max(hi, hz[k]); dlo = std::min(dlo, db[k]); dhi = std::max(dhi, db[k]); }
        if (hi - lo <= kSungMaxSpreadSemis && dhi - dlo <= kSungMaxLevelSpreadDb) { lastStable = absPos; levelDb = e.rmsDb; }
    }
};
} // namespace

struct TriggerEngine::Impl {
    double sr = 48000.0;
    int maxBlock = 512;
    int pre = 96, post = 576, win = 672;    // window = [onset - pre, onset + post)
    int maxWin = 1296;
    float appliedMs = -1.f;                 // window currently configured (effective, clamped)
    int log0 = 0;                           // log2 of tabs[0].n
    std::vector<FftTab> tabs;
    int tab = 0;                            // index of the table used for `win`
    std::vector<float> taper;
    std::vector<float> dct;                 // kNumMfcc * kMelBands

    // live state
    std::vector<float> ring; int64_t ringMask = 0;
    int64_t pos = 0;                        // absolute sample index of next input sample
    DetState det;
    DcBlock dc;
    int warm = 0;                 // samples of detector warm-up left after resetState()
    bool capturing = false; int64_t capStart = 0, capEnd = 0;
    std::vector<float> winBuf;
    std::vector<float> feat;
    Scratch scratch;
    Pending pend[kMaxPending];
    PitchTracker sungPt;                    // internal tracker for ignoreSung when no estimates are passed in
    std::vector<PitchTracker::Estimate> sungEst;
    SungTracker sung;
    std::atomic<int> sungCount{0};
    bool capSungCtx = false;                // onset happened in a sung context
    float capHfPeak = 0.f;                  // max fast/slow HF power ratio over the first ms after the onset
    std::atomic<int> training{-1};
    std::atomic<int> passCount{0};
    std::atomic<int> lastFired{-1};
    std::atomic<float> lastConf{0.f};
    std::atomic<bool> dirty{true};

    // classifier model (cache)
    uint64_t modelSum = 0; bool modelValid = false;
    uint64_t cheapSig = 0;
    int modelCount = 0;
    std::vector<float> modelX;              // kMaxModel * kFeatDim (normalised)
    std::vector<int> modelSlot;
    float mean[kFeatDim] = {}, inv[kFeatDim] = {};
    std::vector<float> zq;

    // training feedback (written on the audio thread, read anywhere)
    std::atomic<float> fbCons[kMaxTriggerSlots];
    std::atomic<float> fbConf[kMaxTriggerSlots][kMaxTriggerSlots];
    std::atomic<int> fbMost[kMaxTriggerSlots];

    Impl() {
        modelX.assign(size_t(kMaxModel) * kFeatDim, 0.f);
        modelSlot.assign(kMaxModel, 0);
        feat.assign(kFeatDim, 0.f);
        zq.assign(kFeatDim, 0.f);
        dct.resize(size_t(kNumMfcc * kMelBands));
        for (int i = 0; i < kNumMfcc; ++i)
            for (int b = 0; b < kMelBands; ++b)
                dct[size_t(i * kMelBands + b)] = float(std::sqrt(2.0 / kMelBands) * std::cos(kPi * (i + 1) * (b + 0.5) / kMelBands));
        for (int s = 0; s < kMaxTriggerSlots; ++s) {
            fbCons[s].store(0.f); fbMost[s].store(-1);
            for (int t = 0; t < kMaxTriggerSlots; ++t) fbConf[s][t].store(0.f);
        }
    }

    int postFor(float ms) const { return std::max(1, int(std::lround(double(effectiveWindowMs(ms)) * 0.001 * sr))); }
    static int log2ceil(int v) { int l = 0; while ((1 << l) < v) ++l; return l; }
    int tabFor(int w) const { return std::min(int(tabs.size()) - 1, std::max(0, log2ceil(w) - log0)); }

    void configure(double sampleRate, int maxBlockSize) {
        sr = sampleRate > 1000.0 ? sampleRate : 48000.0;
        maxBlock = std::max(1, maxBlockSize);
        pre = int(std::lround(0.002 * sr));
        const int minWin = pre + postFor(kTriggerWindowMinMs);
        maxWin = pre + postFor(kTriggerWindowMaxMs);
        log0 = log2ceil(minWin);
        const int log1 = log2ceil(maxWin);
        tabs.assign(size_t(log1 - log0 + 1), FftTab{});
        for (int l = log0; l <= log1; ++l) tabs[size_t(l - log0)].build(l, sr);

        int ringSize = 1;
        while (ringSize < 2 * maxWin + 16) ringSize <<= 1;
        ring.assign(size_t(ringSize), 0.f);
        ringMask = ringSize - 1;
        winBuf.assign(size_t(maxWin), 0.f);
        taper.assign(size_t(maxWin), 1.f);
        scratch.resize(1 << log1);
        sungPt.setRange(kSungMinHz, kSungMaxHz);   // only the sung range matters (shorter window, less CPU)
        sungPt.prepare(sr, maxBlock);
        sungEst.clear();
        sungEst.reserve(size_t(maxBlock / 32 + 64));
        appliedMs = -1.f;
        applyWindow(kTriggerDefaultWindowMs);
        resetState();
    }

    // Allocation-free: buffers are sized for the largest window.
    void applyWindow(float ms) {
        appliedMs = effectiveWindowMs(ms);
        post = postFor(appliedMs);
        win = pre + post;
        tab = tabFor(win);
        makeTaper(taper.data(), win, sr);
        capturing = false;
        dirty.store(true);
    }

    void resetState() {
        dc = DcBlock{};
        dc.setRate(sr);
        warm = int(0.05 * sr);
        std::fill(ring.begin(), ring.end(), 0.f);
        pos = 0;
        det = DetState{};
        capturing = false;
        for (auto& p : pend) p.active = false;
        sungPt.reset();
        sung.clear();
        sungCount.store(0);
    }

    DetParams detParams(const TriggerSettings& s) const {
        DetParams p;
        p.aFast = float(1.0 - std::exp(-1.0 / (0.0015 * sr)));
        p.aSlow = float(1.0 - std::exp(-1.0 / (0.050 * sr)));
        p.aSlowFall = float(1.0 - std::exp(-1.0 / (double(kSlowFallMs) * 0.001 * sr)));
        p.aHp = float(std::exp(-2.0 * kPi * 3000.0 / sr));
        const float sens = std::min(1.f, std::max(0.f, s.sensitivity));
        const float ratioDb = 3.f + 12.f * (1.f - sens);   // 0.5 -> 9 dB power ratio
        p.ratio = std::pow(10.f, ratioDb / 10.f);
        p.gatePow = std::pow(10.f, std::min(0.f, s.gateDb) / 10.f);
        p.minInterval = std::max(0, int(s.minIntervalMs * 0.001 * sr));
        return p;
    }

    static void fft(const FftTab& T, float* re, float* im) {
        const int n = T.n;
        for (int i = 0; i < n; ++i) {
            const int j = T.bitrev[size_t(i)];
            if (j > i) { std::swap(re[i], re[j]); std::swap(im[i], im[j]); }
        }
        for (int len = 2; len <= n; len <<= 1) {
            const int half = len >> 1, step = n / len;
            for (int i = 0; i < n; i += len) {
                for (int k = 0; k < half; ++k) {
                    const float wr = T.cosT[size_t(k * step)], wi = T.sinT[size_t(k * step)];
                    const int a = i + k, b = a + half;
                    const float tr = re[b] * wr - im[b] * wi;
                    const float ti = re[b] * wi + im[b] * wr;
                    re[b] = re[a] - tr; im[b] = im[a] - ti;
                    re[a] += tr; im[a] += ti;
                }
            }
        }
    }

    // w: `wn` samples, onset at index `pre`. Writes kFeatDim values.
    void computeFeatures(const float* w, int wn, const FftTab& T, const float* tp, Scratch& sc, float* out) const {
        const int ps = wn - pre;
        // DC estimate = mean of the 2 ms pre-onset audio (~0 without an offset, so features are unchanged then).
        // A DC offset would otherwise leak into the low mel bands and flatten the zero-crossing rate.
        double dcSum = 0;
        for (int i = 0; i < pre && i < wn; ++i) dcSum += w[i];
        const float dc = pre > 0 ? float(dcSum / pre) : 0.f;
        float* re = sc.re.data(); float* im = sc.im.data();
        for (int i = 0; i < T.n; ++i) { re[i] = i < wn ? (w[i] - dc) * tp[i] : 0.f; im[i] = 0.f; }
        fft(T, re, im);
        const int nb = T.n / 2 + 1;
        double ptot = 0, pf = 0;
        for (int k = 0; k < nb; ++k) {
            const float p = re[k] * re[k] + im[k] * im[k];
            sc.pw[size_t(k)] = p; ptot += p; pf += double(p) * T.binHz[size_t(k)];
        }
        double mtot = 0;
        for (int b = 0; b < kMelBands; ++b) {
            const MelBand& mb = T.mel[size_t(b)];
            double e = 0;
            for (size_t j = 0; j < mb.w.size(); ++j) e += double(mb.w[j]) * sc.pw[size_t(mb.start) + j];
            sc.mel[size_t(b)] = float(e); mtot += e;
        }
        const double eps = 1e-3 * mtot / kMelBands + 1e-18;   // ~30 dB floor below mean band energy: keeps empty bands from adding noise
        for (int b = 0; b < kMelBands; ++b) sc.mel[size_t(b)] = float(std::log(double(sc.mel[size_t(b)]) + eps));
        for (int i = 0; i < kNumMfcc; ++i) {
            double c = 0;
            for (int b = 0; b < kMelBands; ++b) c += double(dct[size_t(i * kMelBands + b)]) * sc.mel[size_t(b)];
            out[i] = float(c);
        }
        // spectral centroid (octaves re 1 kHz)
        const double cent = ptot > 1e-20 ? pf / ptot : 1000.0;
        out[kNumMfcc] = float(std::log2(std::max(20.0, cent) / 1000.0));
        // zero-crossing rate over the post-onset part, in kHz
        int zc = 0;
        for (int i = pre + 1; i < wn; ++i) if ((w[i] - dc >= 0.f) != (w[i - 1] - dc >= 0.f)) ++zc;
        out[kNumMfcc + 1] = float(zc / (double(ps) / sr) / 1000.0);
        // energy shape: log10 fraction of post-onset energy in each third
        double e3[3] = {0, 0, 0};
        for (int i = 0; i < ps; ++i) {
            const double v = double(w[pre + i]) - dc;
            e3[std::min(2, i * 3 / ps)] += v * v;
        }
        const double et = e3[0] + e3[1] + e3[2] + 1e-20;
        for (int j = 0; j < 3; ++j) out[kNumMfcc + 2 + j] = float(std::max(-4.0, std::log10(e3[j] / et + 1e-12)));
    }

    static uint64_t mix(uint64_t h, uint64_t v) { h ^= v; h *= 1099511628211ULL; return h; }
    static uint64_t fbits(float v) { uint32_t b; std::memcpy(&b, &v, 4); return b; }

    bool usable(const TriggerSlot& sl) const { return sl.enabled && windowCompatible(sl.trainedWindowMs, appliedMs); }

    // O(slots): catches enable/clear/training/window changes on every block without hashing all examples.
    uint64_t cheapSignature(const TriggerSlot* slots) const {
        uint64_t h = 1469598103934665603ULL;
        h = mix(h, fbits(appliedMs));
        for (int s = 0; s < kMaxTriggerSlots; ++s) {
            const TriggerSlot& sl = slots[s];
            h = mix(h, uint64_t(s * 131 + (sl.enabled ? 1 : 0)));
            h = mix(h, uint64_t(sl.examples.size()));
            h = mix(h, fbits(sl.trainedWindowMs));
            h = mix(h, uint64_t(reinterpret_cast<uintptr_t>(sl.examples.data())));
        }
        return h;
    }

    uint64_t trainingChecksum(const TriggerSlot* slots) const {
        uint64_t h = 1469598103934665603ULL;
        h = mix(h, fbits(appliedMs));
        for (int s = 0; s < kMaxTriggerSlots; ++s) {
            const TriggerSlot& sl = slots[s];
            h = mix(h, uint64_t(s * 131 + (sl.enabled ? 1 : 0)));
            h = mix(h, uint64_t(sl.examples.size()));
            h = mix(h, fbits(sl.trainedWindowMs));
            for (const auto& e : sl.examples) {
                h = mix(h, uint64_t(e.size()));
                for (float v : e) h = mix(h, fbits(v));
            }
        }
        return h;
    }

    static bool validExample(const std::vector<float>& e) {
        if (int(e.size()) != kFeatDim) return false;
        for (float f : e) if (!std::isfinite(f)) return false;
        return true;
    }

    void ensureModel(const TriggerSlot* slots) {
        cheapSig = cheapSignature(slots);
        const uint64_t sum = trainingChecksum(slots);
        if (modelValid && sum == modelSum) return;
        modelSum = sum; modelValid = true;
        modelCount = 0;
        double m[kFeatDim] = {}, v[kFeatDim] = {};
        for (int s = 0; s < kMaxTriggerSlots; ++s) {
            if (!usable(slots[s])) continue;
            int used = 0;
            for (const auto& e : slots[s].examples) {
                if (used >= kMaxExamplesPerSlot || modelCount >= kMaxModel) break;
                if (!validExample(e)) continue;
                std::copy(e.begin(), e.end(), modelX.begin() + size_t(modelCount) * kFeatDim);
                modelSlot[size_t(modelCount)] = s;
                for (int d = 0; d < kFeatDim; ++d) m[d] += e[size_t(d)];
                ++modelCount; ++used;
            }
        }
        if (modelCount > 0) {
            // Per-feature scale: pooled within-slot variance (what matters for nearest-neighbour matching), shrunk
            // towards the global variance when there are few degrees of freedom, plus a small absolute floor.
            double cm[kMaxTriggerSlots][kFeatDim] = {};
            int cn[kMaxTriggerSlots] = {};
            for (int i = 0; i < modelCount; ++i) {
                const int s = modelSlot[size_t(i)];
                ++cn[s];
                for (int d = 0; d < kFeatDim; ++d) cm[s][d] += modelX[size_t(i) * kFeatDim + d];
            }
            int dofW = 0;
            for (int s = 0; s < kMaxTriggerSlots; ++s) {
                if (cn[s] > 0) { dofW += cn[s] - 1; for (int d = 0; d < kFeatDim; ++d) cm[s][d] /= cn[s]; }
            }
            for (int d = 0; d < kFeatDim; ++d) m[d] /= modelCount;
            double w[kFeatDim] = {};
            for (int i = 0; i < modelCount; ++i) {
                const int s = modelSlot[size_t(i)];
                for (int d = 0; d < kFeatDim; ++d) {
                    const double x = modelX[size_t(i) * kFeatDim + d];
                    v[d] += (x - m[d]) * (x - m[d]);
                    w[d] += (x - cm[s][d]) * (x - cm[s][d]);
                }
            }
            constexpr double kShrinkDof = 3.0;
            for (int d = 0; d < kFeatDim; ++d) {
                const double g = v[d] / modelCount;
                const double var = (w[d] + kShrinkDof * g) / (dofW + kShrinkDof);
                mean[d] = float(m[d]); inv[d] = float(1.0 / std::sqrt(var + 1e-4));
            }
            for (int i = 0; i < modelCount; ++i)
                for (int d = 0; d < kFeatDim; ++d) {
                    float& x = modelX[size_t(i) * kFeatDim + d];
                    x = (x - mean[d]) * inv[d];
                }
        }
        computeFeedback(slots);
    }

    void computeFeedback(const TriggerSlot* slots) {
        // consistency: fixed reference scales, any slot with >= 2 valid examples
        for (int s = 0; s < kMaxTriggerSlots; ++s) {
            double c[kFeatDim] = {};
            int n = 0;
            for (const auto& e : slots[s].examples) {
                if (n >= kMaxExamplesPerSlot) break;
                if (!validExample(e)) continue;
                for (int d = 0; d < kFeatDim; ++d) c[d] += e[size_t(d)];
                ++n;
            }
            float cons = 0.f;
            if (n >= 2) {
                for (int d = 0; d < kFeatDim; ++d) c[d] /= n;
                double ss = 0;
                int k = 0;
                for (const auto& e : slots[s].examples) {
                    if (k >= kMaxExamplesPerSlot) break;
                    if (!validExample(e)) continue;
                    for (int d = 0; d < kFeatDim; ++d) { const double z = (e[size_t(d)] - c[d]) / kRefSpread[d]; ss += z * z; }
                    ++k;
                }
                const double D2 = ss / (double(n - 1) * kFeatDim);
                cons = float(std::exp(-0.69314718 * D2));
            }
            fbCons[s].store(cons);
        }
        // confusion: leave-one-out soft nearest neighbour in the model space
        int cn[kMaxTriggerSlots] = {};
        for (int i = 0; i < modelCount; ++i) ++cn[modelSlot[size_t(i)]];
        double acc[kMaxTriggerSlots][kMaxTriggerSlots] = {};
        for (int i = 0; i < modelCount; ++i) {
            const int s = modelSlot[size_t(i)];
            if (cn[s] < 2) continue;
            double nn[kMaxTriggerSlots];
            for (auto& v : nn) v = std::numeric_limits<double>::max();
            const float* xi = &modelX[size_t(i) * kFeatDim];
            for (int j = 0; j < modelCount; ++j) {
                if (j == i) continue;
                const int t = modelSlot[size_t(j)];
                const float* xj = &modelX[size_t(j) * kFeatDim];
                double d2 = 0;
                for (int d = 0; d < kFeatDim; ++d) { const double q = double(xi[d]) - xj[d]; d2 += q * q; }
                nn[t] = std::min(nn[t], d2 / kFeatDim);
            }
            double dmin = std::numeric_limits<double>::max();
            for (int t = 0; t < kMaxTriggerSlots; ++t) if (cn[t] >= 2) dmin = std::min(dmin, nn[t]);
            double wt[kMaxTriggerSlots] = {}, wsum = 0;
            for (int t = 0; t < kMaxTriggerSlots; ++t) {
                if (cn[t] < 2) continue;
                wt[t] = std::exp(-(nn[t] - dmin) / (2 * kConfTau * kConfTau));
                wsum += wt[t];
            }
            for (int t = 0; t < kMaxTriggerSlots; ++t) if (t != s && cn[t] >= 2) acc[s][t] += wt[t] / wsum;
        }
        for (int a = 0; a < kMaxTriggerSlots; ++a) {
            int best = -1; float bestC = -1.f;
            for (int b = 0; b < kMaxTriggerSlots; ++b) {
                float c = 0.f;
                if (a != b && cn[a] >= 2 && cn[b] >= 2) c = float(std::min(1.0, acc[a][b] / cn[a] + acc[b][a] / cn[b]));
                fbConf[a][b].store(c);
                if (a != b && cn[a] >= 2 && cn[b] >= 2 && c > bestC) { bestC = c; best = b; }
            }
            fbMost[a].store(best);
        }
    }

    // Returns winning slot (or -1 if no model), similarity in `sim`.
    int classify(const float* f, float& sim) {
        sim = 0.f;
        if (modelCount == 0) return -1;
        for (int d = 0; d < kFeatDim; ++d) zq[size_t(d)] = (f[d] - mean[d]) * inv[d];
        float bestD[kKnn]; int bestI[kKnn];
        for (int j = 0; j < kKnn; ++j) { bestD[j] = std::numeric_limits<float>::max(); bestI[j] = -1; }
        for (int i = 0; i < modelCount; ++i) {
            const float* x = &modelX[size_t(i) * kFeatDim];
            float d2 = 0;
            for (int d = 0; d < kFeatDim; ++d) { const float t = x[d] - zq[size_t(d)]; d2 += t * t; }
            if (d2 < bestD[kKnn - 1]) {
                int j = kKnn - 1;
                while (j > 0 && bestD[j - 1] > d2) { bestD[j] = bestD[j - 1]; bestI[j] = bestI[j - 1]; --j; }
                bestD[j] = d2; bestI[j] = i;
            }
        }
        float score[kMaxTriggerSlots] = {};
        float nearest[kMaxTriggerSlots];
        for (auto& v : nearest) v = std::numeric_limits<float>::max();
        for (int j = 0; j < kKnn; ++j) {
            if (bestI[j] < 0) continue;
            const float d = std::sqrt(bestD[j] / kFeatDim);
            const int s = modelSlot[size_t(bestI[j])];
            score[s] += 1.f / (d + 0.05f);
            nearest[s] = std::min(nearest[s], d);
        }
        int win_ = -1; float bs = 0;
        for (int s = 0; s < kMaxTriggerSlots; ++s) if (score[s] > bs) { bs = score[s]; win_ = s; }
        if (win_ < 0) return -1;
        const float r = nearest[win_] / kSimScale;
        sim = std::exp(-0.69314718f * r * r);
        return win_;
    }

    static int velocityFor(float peak, const TriggerSettings& st) {
        const float db = 20.f * std::log10(std::max(peak, 1e-9f));
        const float lo = std::min(st.gateDb, -6.f), hi = -3.f;
        const float u = std::min(1.f, std::max(0.f, (db - lo) / (hi - lo)));
        const float s = std::isfinite(st.sensitivity) ? std::min(1.f, std::max(0.f, st.sensitivity)) : 0.5f;
        const float vMin = s <= 0.5f ? 100.f - 160.f * s : 20.f - 38.f * (s - 0.5f);
        const float gamma = std::pow(2.f, 2.f * s - 1.f);
        const float v = vMin + (127.f - vMin) * std::pow(u, gamma);
        return std::min(127, std::max(1, int(std::lround(v))));
    }
};

TriggerEngine::TriggerEngine() : impl(new Impl) { impl->configure(48000.0, 512); }
TriggerEngine::~TriggerEngine() { delete impl; }

void TriggerEngine::prepare(double sampleRate, int maxBlockSize) {
    impl->configure(sampleRate, maxBlockSize);
    impl->applyWindow(settings.windowMs);
}
void TriggerEngine::reset() { impl->resetState(); }

void TriggerEngine::armTraining(int slot) {
    impl->passCount.store(0);
    impl->training.store((slot >= 0 && slot < kMaxTriggerSlots) ? slot : -1);
}
int TriggerEngine::trainingSlot() const { return impl->training.load(); }
int TriggerEngine::examplesThisPass() const { return impl->passCount.load(); }
int TriggerEngine::examplesIn(int slot) const { return (slot >= 0 && slot < kMaxTriggerSlots) ? int(slots[slot].examples.size()) : 0; }
void TriggerEngine::clearSlot(int slot) {
    if (slot < 0 || slot >= kMaxTriggerSlots) return;
    slots[slot].examples.clear();
    slots[slot].trainedWindowMs = 0.f;
    impl->dirty.store(true);
}
bool TriggerEngine::needsRetrain(int slot) const {
    if (slot < 0 || slot >= kMaxTriggerSlots || slots[slot].examples.empty()) return false;
    return !windowCompatible(slots[slot].trainedWindowMs, effectiveWindowMs(settings.windowMs));
}

float TriggerEngine::consistency(int slot) const { return (slot >= 0 && slot < kMaxTriggerSlots) ? impl->fbCons[slot].load() : 0.f; }
float TriggerEngine::confusion(int a, int b) const {
    if (a < 0 || b < 0 || a >= kMaxTriggerSlots || b >= kMaxTriggerSlots) return 0.f;
    return impl->fbConf[a][b].load();
}
int TriggerEngine::mostConfusedWith(int slot) const { return (slot >= 0 && slot < kMaxTriggerSlots) ? impl->fbMost[slot].load() : -1; }

int TriggerEngine::latencySamples() const { return impl->postFor(settings.windowMs); }
int TriggerEngine::lastFired() const { return impl->lastFired.load(); }
float TriggerEngine::lastConfidence() const { return impl->lastConf.load(); }

void TriggerEngine::allNotesOff(MidiOut& out, int sampleOffset) {
    for (auto& p : impl->pend)
        if (p.active) { out.push_back(MidiEvent::noteOff(sampleOffset, p.ch, p.note)); p.active = false; }
}

int TriggerEngine::sungSuppressed() const { return impl->sungCount.load(); }

void TriggerEngine::process(const float* x, int n, MidiOut& out) { process(x, n, out, nullptr); }

void TriggerEngine::process(const float* x, int n, MidiOut& out, const std::vector<PitchTracker::Estimate>* pitchEst) {
    Impl& m = *impl;
    if (!x || n <= 0) return;
    // ignoreSung: pitch estimates for this block (external, or from the internal tracker).
    const std::vector<PitchTracker::Estimate>* est = nullptr;
    if (settings.ignoreSung) {
        if (pitchEst) est = pitchEst;
        else {
            m.sungEst.clear();
            if (int(m.sungEst.capacity()) >= n / 32 + 8) { m.sungPt.process(x, n, m.sungEst); est = &m.sungEst; }
        }
    }
    size_t estIdx = 0;
    if (effectiveWindowMs(settings.windowMs) != m.appliedMs) m.applyWindow(settings.windowMs);
    if (m.dirty.exchange(false) || m.cheapSignature(slots) != m.cheapSig) m.ensureModel(slots);

    const DetParams dp = m.detParams(settings);
    const int ch = std::min(16, std::max(1, settings.channel));
    const int64_t noteLen = std::max<int64_t>(1, int64_t(settings.noteLengthMs * 0.001 * m.sr));

    // earliest pending note-off (cheap per-sample check)
    int64_t nextDue = std::numeric_limits<int64_t>::max();
    for (const auto& p : m.pend) if (p.active) nextDue = std::min(nextDue, p.due);

    for (int i = 0; i < n; ++i) {
        const int64_t t = m.pos;
        if (t >= nextDue) {
            nextDue = std::numeric_limits<int64_t>::max();
            for (auto& p : m.pend) {
                if (!p.active) continue;
                if (p.due <= t) { out.push_back(MidiEvent::noteOff(i, p.ch, p.note)); p.active = false; }
                else nextDue = std::min(nextDue, p.due);
            }
        }
        if (est) while (estIdx < est->size() && (*est)[estIdx].sampleOffset <= i) m.sung.add((*est)[estIdx++], t);
        const float s = std::isfinite(x[i]) ? x[i] : 0.f;
        m.ring[size_t(t & m.ringMask)] = s;
        bool onset = detStep(dp, m.det, m.dc.run(s));
        if (m.capturing && t - (m.capStart + m.pre) < int64_t(0.001 * m.sr))
            m.capHfPeak = std::max(m.capHfPeak, m.det.fH / std::max(1e-20f, m.det.sH));
        if (m.warm > 0) {
            // Warm-up after reset(): the 50 ms slow envelope starts at zero, so steady background (hum, room noise)
            // above the gate would look like an onset. Ignore onsets until the envelope has settled and keep the
            // detector armed.
            --m.warm;
            if (onset) { onset = false; m.det.armed = true; m.det.sinceOnset = std::numeric_limits<int>::max() / 2; }
        }
        if (onset && !m.capturing) {
            m.capturing = true;
            m.capStart = t - m.pre;
            m.capEnd = t + m.post;   // exclusive
            m.capSungCtx = est && t - m.sung.lastStable <= int64_t(double(kSungHoldMs) * 0.001 * m.sr);
            m.capHfPeak = m.det.fH / std::max(1e-20f, m.det.sH);
        }
        if (m.capturing && t == m.capEnd - 1) {
            m.capturing = false;
            float peak = 0.f;
            for (int k = 0; k < m.win; ++k) {
                const float v = m.ring[size_t((m.capStart + k) & m.ringMask)];
                m.winBuf[size_t(k)] = v;
                if (k >= m.pre) peak = std::max(peak, std::fabs(v));
            }
            m.computeFeatures(m.winBuf.data(), m.win, m.tabs[size_t(m.tab)], m.taper.data(), m.scratch, m.feat.data());
            int tr = m.training.load();
            // ignoreSung: in a sung context only a clear percussive transient (abrupt HF burst, peak well above the
            // voice level) may fire.
            const bool percussive = m.capHfPeak >= kPercHfRatio && 20.f * std::log10(std::max(peak, 1e-9f)) >= m.sung.levelDb + kPercOverVoiceDb;
            const bool sungSkip = settings.ignoreSung && m.capSungCtx && !percussive && !(tr >= 0 && tr < kMaxTriggerSlots);
            if (sungSkip) { m.sungCount.fetch_add(1); ++m.pos; continue; }
            if (tr >= 0 && tr < kMaxTriggerSlots) {
                TriggerSlot& sl = slots[tr];
                // examples recorded at another window length cannot be mixed with new ones
                if (!sl.examples.empty() && !windowCompatible(sl.trainedWindowMs, m.appliedMs)) sl.examples.clear();
                if (int(sl.examples.size()) < kMaxExamplesPerSlot) {   // training mode: bounded allocation
                    sl.examples.push_back(m.feat);
                    sl.trainedWindowMs = m.appliedMs;
                    m.passCount.fetch_add(1);
                }
                const int perPass = std::min(kMaxExamplesPerSlot, std::max(1, settings.examplesPerPass));
                if (m.passCount.load() >= perPass || int(sl.examples.size()) >= kMaxExamplesPerSlot)
                    m.training.compare_exchange_strong(tr, -1);   // auto-disarm (unless re-armed meanwhile)
                m.ensureModel(slots);   // training changed: refresh model + feedback
            } else {
                m.ensureModel(slots);
                float sim = 0.f;
                const int slot = m.classify(m.feat.data(), sim);
                if (slot >= 0) {
                    m.lastConf.store(sim);
                    if (sim >= settings.minMatch) {
                        const TriggerSlot& sl = slots[slot];
                        const int note = std::min(127, std::max(0, sl.note));
                        int vel = sl.fixedVelocity > 0 ? sl.fixedVelocity : settings.fixedVelocity;
                        vel = std::min(127, std::max(1, vel));
                        if (settings.dynamicVelocity && sl.dynamicVelocity) vel = Impl::velocityFor(peak, settings);
                        // retrigger of a still-sounding note: close it first
                        Pending* freeP = nullptr; Pending* oldest = &m.pend[0];
                        for (auto& p : m.pend) {
                            if (p.active && p.note == note && p.ch == ch) { out.push_back(MidiEvent::noteOff(i, p.ch, p.note)); p.active = false; }
                            if (!p.active && !freeP) freeP = &p;
                            if (p.active && p.due < oldest->due) oldest = &p;
                        }
                        if (!freeP) { out.push_back(MidiEvent::noteOff(i, oldest->ch, oldest->note)); oldest->active = false; freeP = oldest; }
                        out.push_back(MidiEvent::noteOn(i, ch, note, vel));
                        *freeP = Pending{true, note, ch, t + noteLen};
                        nextDue = std::min(nextDue, t + noteLen);
                        m.lastFired.store(slot);
                    }
                }
            }
        }
        ++m.pos;
    }
}

std::vector<float> TriggerEngine::featuresFor(const float* x, int n) const {
    const Impl& m = *impl;
    const int wn = m.pre + m.postFor(settings.windowMs);
    std::vector<float> w(size_t(wn), 0.f), f(kFeatDim, 0.f), tp(size_t(wn), 1.f);
    if (!x || n <= 0) return f;
    // Run the same onset detector (fresh state, as after silence) to find the onset exactly as the live path would.
    const DetParams dp = m.detParams(settings);
    DetState st;
    DcBlock dcb;
    dcb.setRate(m.sr);
    int onset = 0;
    for (int i = 0; i < n; ++i) {
        const float s = std::isfinite(x[i]) ? x[i] : 0.f;
        if (detStep(dp, st, dcb.run(s))) { onset = i; break; }
    }
    for (int k = 0; k < wn; ++k) {
        const int idx = onset - m.pre + k;
        if (idx >= 0 && idx < n) w[size_t(k)] = std::isfinite(x[idx]) ? x[idx] : 0.f;
    }
    makeTaper(tp.data(), wn, m.sr);
    const FftTab& T = m.tabs[size_t(m.tabFor(wn))];
    Scratch sc; sc.resize(T.n);
    m.computeFeatures(w.data(), wn, T, tp.data(), sc, f.data());
    return f;
}

// ---- persistence ----
// Version 2:
//   VOXTRIG 2 <dim> <numSlots>
//   slot <index> <note> <enabled> <dynVel> <fixedVel> <trainedWindowMs> <numExamples> <nameLen>:<name bytes>
//   <dim floats>   (one line per example)
//   end
// Version 1 (read only): slot lines are "slot <index> <note> <enabled> <numExamples> <nameLen>:<name>"; examples
// were recorded with a 19.3 ms window (kTriggerLegacyWindowMs), velocity fields take their defaults.
std::string TriggerEngine::serialize() const {
    std::ostringstream os;
    os.imbue(std::locale::classic());
    os.precision(9);
    os << kMagic << ' ' << kFormatVersion << ' ' << kFeatDim << ' ' << kMaxTriggerSlots << '\n';
    for (int s = 0; s < kMaxTriggerSlots; ++s) {
        const TriggerSlot& sl = slots[s];
        int cnt = 0;
        for (const auto& e : sl.examples) if (int(e.size()) == kFeatDim && cnt < kMaxExamplesPerSlot) ++cnt;
        const float wms = std::isfinite(sl.trainedWindowMs) ? std::min(100.f, std::max(0.f, sl.trainedWindowMs)) : 0.f;
        os << "slot " << s << ' ' << std::min(127, std::max(0, sl.note)) << ' ' << (sl.enabled ? 1 : 0) << ' '
           << (sl.dynamicVelocity ? 1 : 0) << ' ' << std::min(127, std::max(0, sl.fixedVelocity)) << ' ' << wms << ' '
           << cnt << ' ' << sl.name.size() << ':' << sl.name << '\n';
        int written = 0;
        for (const auto& e : sl.examples) {
            if (int(e.size()) != kFeatDim || written >= kMaxExamplesPerSlot) continue;
            for (int d = 0; d < kFeatDim; ++d) os << (d ? " " : "") << (std::isfinite(e[size_t(d)]) ? e[size_t(d)] : 0.f);
            os << '\n';
            ++written;
        }
    }
    os << "end\n";
    return os.str();
}

bool TriggerEngine::deserialize(const std::string& str) {
    if (str.size() > (1u << 22)) return false;
    std::istringstream is(str);
    is.imbue(std::locale::classic());
    std::string magic; int ver = 0, dim = 0, ns = 0;
    if (!(is >> magic >> ver >> dim >> ns)) return false;
    if (magic != kMagic || (ver != 1 && ver != 2) || dim != kFeatDim || ns < 0 || ns > kMaxTriggerSlots) return false;
    TriggerSlot tmp[kMaxTriggerSlots];
    bool seen[kMaxTriggerSlots] = {};
    for (int k = 0; k < ns; ++k) {
        std::string tag; int idx = -1, note = -1, en = -1, cnt = -1, dyn = 1, fixv = 110;
        double wms = kTriggerLegacyWindowMs;
        if (!(is >> tag >> idx >> note >> en) || tag != "slot") return false;
        if (ver >= 2 && !(is >> dyn >> fixv >> wms)) return false;
        if (!(is >> cnt)) return false;
        if (idx < 0 || idx >= kMaxTriggerSlots || seen[idx]) return false;
        if (note < 0 || note > 127 || (en != 0 && en != 1) || cnt < 0 || cnt > kMaxExamplesPerSlot) return false;
        if ((dyn != 0 && dyn != 1) || fixv < 0 || fixv > 127 || !std::isfinite(wms) || wms < 0.0 || wms > 100.0) return false;
        long long nameLen = -1; char colon = 0;
        if (!(is >> nameLen) || nameLen < 0 || nameLen > 256) return false;
        if (!is.get(colon) || colon != ':') return false;
        std::string name(size_t(nameLen), '\0');
        if (nameLen > 0 && !is.read(&name[0], std::streamsize(nameLen))) return false;
        TriggerSlot sl;
        sl.name = name; sl.note = note; sl.enabled = en == 1;
        sl.dynamicVelocity = dyn == 1; sl.fixedVelocity = fixv;
        sl.trainedWindowMs = cnt > 0 ? float(wms) : 0.f;
        for (int e = 0; e < cnt; ++e) {
            std::vector<float> v(static_cast<size_t>(kFeatDim));
            for (int d = 0; d < kFeatDim; ++d) {
                double val;
                if (!(is >> val) || !std::isfinite(val) || std::fabs(val) > 1e6) return false;
                v[size_t(d)] = float(val);
            }
            sl.examples.push_back(std::move(v));
        }
        seen[idx] = true;
        tmp[idx] = std::move(sl);
    }
    std::string endTag;
    if (!(is >> endTag) || endTag != "end") return false;
    for (int s = 0; s < kMaxTriggerSlots; ++s) slots[s] = std::move(tmp[s]);
    impl->modelValid = false;
    impl->dirty.store(true);
    return true;
}

} // namespace vox
