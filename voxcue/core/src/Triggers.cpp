// VoxCue — few-shot beatbox triggers.
//
// Pipeline (per sample, real-time safe):
//   1. Onset detector: broadband + high-passed (~3 kHz, 12 dB/oct) power envelopes, each with a fast (1.5 ms)
//      and slow (50 ms) one-pole follower. Onset when fast > ratio * slow (ratio from sensitivity) and
//      fast > gate. Re-arms only after minIntervalMs AND the fast envelope fell 10 dB below its peak (or below gate).
//   2. Feature window: ~21.3 ms captured from a ring buffer, starting 2 ms before the onset. The decision is made
//      when the window completes (latencySamples() after the onset).
//   3. Features (17 dims): MFCC c1..c12 from a 24-band log-mel spectrum (own radix-2 FFT), log2 spectral centroid,
//      zero-crossing rate (kHz), and log10 energy fractions of the three post-onset sub-windows (attack/decay shape).
//   4. Classifier: per-feature standardisation using stats from all usable training examples (mean; pooled
//      within-slot std shrunk towards the global std), recomputed whenever the training data changes (detected by
//      checksum); distance-weighted k-NN (k = 3). Similarity = exp(-ln2 (d/d0)^2), d0 = 3.2, with d = RMS
//      standardised distance to the nearest example of the winning slot.
//   5. MIDI: note-on at the decision sample, note-off after noteLengthMs (scheduled across blocks).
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
constexpr int kMaxExamplesPerSlot = 32;
constexpr int kMaxModel = kMaxTriggerSlots * kMaxExamplesPerSlot;
constexpr int kMaxPending = 64;
constexpr int kKnn = 3;
constexpr float kSimScale = 3.2f;          // d0: RMS distance (in within-slot std units) at which similarity = 0.5
constexpr const char* kMagic = "VOXTRIG";
constexpr int kFormatVersion = 1;

struct DetParams {
    float aFast = 0, aSlow = 0, aHp = 0;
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

// Returns true at the onset sample.
inline bool detStep(const DetParams& p, DetState& s, float x) {
    const float h1 = p.aHp * (s.h1 + x - s.xPrev);
    const float h2 = p.aHp * (s.h2 + h1 - s.h1);
    s.xPrev = x; s.h1 = h1; s.h2 = h2;
    const float pb = x * x, ph = h2 * h2;
    s.fB = flushTiny(s.fB + p.aFast * (pb - s.fB));
    s.sB = flushTiny(s.sB + p.aSlow * (pb - s.sB));
    s.fH = flushTiny(s.fH + p.aFast * (ph - s.fH));
    s.sH = flushTiny(s.sH + p.aSlow * (ph - s.sH));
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

struct Pending { bool active = false; int note = 0, ch = 10; int64_t due = 0; };
} // namespace

struct TriggerEngine::Impl {
    double sr = 48000.0;
    int maxBlock = 512;
    int pre = 96, post = 928, win = 1024;   // window = [onset - pre, onset + post)
    int fftN = 1024, fftLog = 10;
    std::vector<float> taper;
    std::vector<float> cosT, sinT;          // twiddles, size fftN/2
    std::vector<int> bitrev;
    std::vector<MelBand> mel;
    std::vector<float> dct;                 // kNumMfcc * kMelBands
    std::vector<float> binHz;

    // live state
    std::vector<float> ring; int64_t ringMask = 0;
    int64_t pos = 0;                        // absolute sample index of next input sample
    DetState det;
    bool capturing = false; int64_t capStart = 0, capEnd = 0;
    std::vector<float> winBuf;
    std::vector<float> feat;
    Scratch scratch;
    Pending pend[kMaxPending];
    int training = -1;
    std::atomic<int> lastFired{-1};
    std::atomic<float> lastConf{0.f};

    // classifier model (cache)
    uint64_t modelSum = 0; bool modelValid = false;
    int modelCount = 0;
    std::vector<float> modelX;              // kMaxModel * kFeatDim (normalised)
    std::vector<int> modelSlot;
    float mean[kFeatDim] = {}, inv[kFeatDim] = {};
    std::vector<float> zq;

    Impl() {
        modelX.assign(size_t(kMaxModel) * kFeatDim, 0.f);
        modelSlot.assign(kMaxModel, 0);
        feat.assign(kFeatDim, 0.f);
        zq.assign(kFeatDim, 0.f);
    }

    void configure(double sampleRate, int maxBlockSize) {
        sr = sampleRate > 1000.0 ? sampleRate : 48000.0;
        maxBlock = std::max(1, maxBlockSize);
        win = int(std::lround(0.0213 * sr));
        pre = int(std::lround(0.002 * sr));
        post = win - pre;
        fftN = 1; fftLog = 0;
        while (fftN < win) { fftN <<= 1; ++fftLog; }

        // Tukey-like taper: 0.5 ms raised-cosine ramps at both ends
        taper.assign(size_t(win), 1.f);
        const int ramp = std::max(1, int(0.0005 * sr));
        for (int i = 0; i < ramp && i < win / 2; ++i) {
            const float g = float(0.5 - 0.5 * std::cos(kPi * (i + 0.5) / ramp));
            taper[size_t(i)] = g; taper[size_t(win - 1 - i)] = g;
        }
        cosT.resize(size_t(fftN / 2)); sinT.resize(size_t(fftN / 2));
        for (int i = 0; i < fftN / 2; ++i) { cosT[size_t(i)] = float(std::cos(2 * kPi * i / fftN)); sinT[size_t(i)] = float(-std::sin(2 * kPi * i / fftN)); }
        bitrev.resize(size_t(fftN));
        for (int i = 0; i < fftN; ++i) {
            int r = 0;
            for (int b = 0; b < fftLog; ++b) if (i & (1 << b)) r |= 1 << (fftLog - 1 - b);
            bitrev[size_t(i)] = r;
        }
        const int nb = fftN / 2 + 1;
        binHz.resize(size_t(nb));
        for (int k = 0; k < nb; ++k) binHz[size_t(k)] = float(k * sr / fftN);

        // mel filterbank
        auto hz2mel = [](double f) { return 2595.0 * std::log10(1.0 + f / 700.0); };
        auto mel2hz = [](double m) { return 700.0 * (std::pow(10.0, m / 2595.0) - 1.0); };
        const double fmin = 60.0, fmax = std::min(16000.0, 0.48 * sr);
        double edges[kMelBands + 2];
        for (int i = 0; i < kMelBands + 2; ++i) edges[i] = mel2hz(hz2mel(fmin) + (hz2mel(fmax) - hz2mel(fmin)) * i / (kMelBands + 1));
        mel.assign(kMelBands, MelBand{});
        const double binW = sr / fftN;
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
        dct.resize(size_t(kNumMfcc * kMelBands));
        for (int i = 0; i < kNumMfcc; ++i)
            for (int b = 0; b < kMelBands; ++b)
                dct[size_t(i * kMelBands + b)] = float(std::sqrt(2.0 / kMelBands) * std::cos(kPi * (i + 1) * (b + 0.5) / kMelBands));

        int ringSize = 1;
        while (ringSize < 2 * win + 16) ringSize <<= 1;
        ring.assign(size_t(ringSize), 0.f);
        ringMask = ringSize - 1;
        winBuf.assign(size_t(win), 0.f);
        scratch.resize(fftN);
        resetState();
    }

    void resetState() {
        std::fill(ring.begin(), ring.end(), 0.f);
        pos = 0;
        det = DetState{};
        capturing = false;
        for (auto& p : pend) p.active = false;
    }

    DetParams detParams(const TriggerSettings& s) const {
        DetParams p;
        p.aFast = float(1.0 - std::exp(-1.0 / (0.0015 * sr)));
        p.aSlow = float(1.0 - std::exp(-1.0 / (0.050 * sr)));
        p.aHp = float(std::exp(-2.0 * kPi * 3000.0 / sr));
        const float sens = std::min(1.f, std::max(0.f, s.sensitivity));
        const float ratioDb = 3.f + 12.f * (1.f - sens);   // 0.5 -> 9 dB power ratio
        p.ratio = std::pow(10.f, ratioDb / 10.f);
        p.gatePow = std::pow(10.f, std::min(0.f, s.gateDb) / 10.f);
        p.minInterval = std::max(0, int(s.minIntervalMs * 0.001 * sr));
        return p;
    }

    void fft(float* re, float* im) const {
        const int n = fftN;
        for (int i = 0; i < n; ++i) {
            const int j = bitrev[size_t(i)];
            if (j > i) { std::swap(re[i], re[j]); std::swap(im[i], im[j]); }
        }
        for (int len = 2; len <= n; len <<= 1) {
            const int half = len >> 1, step = n / len;
            for (int i = 0; i < n; i += len) {
                for (int k = 0; k < half; ++k) {
                    const float wr = cosT[size_t(k * step)], wi = sinT[size_t(k * step)];
                    const int a = i + k, b = a + half;
                    const float tr = re[b] * wr - im[b] * wi;
                    const float ti = re[b] * wi + im[b] * wr;
                    re[b] = re[a] - tr; im[b] = im[a] - ti;
                    re[a] += tr; im[a] += ti;
                }
            }
        }
    }

    // w: `win` samples, onset at index `pre`. Writes kFeatDim values.
    void computeFeatures(const float* w, Scratch& sc, float* out) const {
        float* re = sc.re.data(); float* im = sc.im.data();
        for (int i = 0; i < fftN; ++i) { re[i] = i < win ? w[i] * taper[size_t(i)] : 0.f; im[i] = 0.f; }
        fft(re, im);
        const int nb = fftN / 2 + 1;
        double ptot = 0, pf = 0;
        for (int k = 0; k < nb; ++k) {
            const float p = re[k] * re[k] + im[k] * im[k];
            sc.pw[size_t(k)] = p; ptot += p; pf += double(p) * binHz[size_t(k)];
        }
        double mtot = 0;
        for (int b = 0; b < kMelBands; ++b) {
            const MelBand& mb = mel[size_t(b)];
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
        for (int i = pre + 1; i < win; ++i) if ((w[i] >= 0.f) != (w[i - 1] >= 0.f)) ++zc;
        out[kNumMfcc + 1] = float(zc / (double(post) / sr) / 1000.0);
        // energy shape: log10 fraction of post-onset energy in each third
        double e3[3] = {0, 0, 0};
        for (int i = 0; i < post; ++i) {
            const double v = w[pre + i];
            e3[std::min(2, i * 3 / post)] += v * v;
        }
        const double et = e3[0] + e3[1] + e3[2] + 1e-20;
        for (int j = 0; j < 3; ++j) out[kNumMfcc + 2 + j] = float(std::max(-4.0, std::log10(e3[j] / et + 1e-12)));
    }

    static uint64_t mix(uint64_t h, uint64_t v) { h ^= v; h *= 1099511628211ULL; return h; }

    uint64_t trainingChecksum(const TriggerSlot* slots) const {
        uint64_t h = 1469598103934665603ULL;
        for (int s = 0; s < kMaxTriggerSlots; ++s) {
            const TriggerSlot& sl = slots[s];
            h = mix(h, uint64_t(s * 131 + (sl.enabled ? 1 : 0)));
            h = mix(h, uint64_t(sl.examples.size()));
            if (!sl.enabled) continue;
            for (const auto& e : sl.examples) {
                h = mix(h, uint64_t(e.size()));
                for (float v : e) { uint32_t b; std::memcpy(&b, &v, 4); h = mix(h, b); }
            }
        }
        return h;
    }

    void ensureModel(const TriggerSlot* slots) {
        const uint64_t sum = trainingChecksum(slots);
        if (modelValid && sum == modelSum) return;
        modelSum = sum; modelValid = true;
        modelCount = 0;
        double m[kFeatDim] = {}, v[kFeatDim] = {};
        for (int s = 0; s < kMaxTriggerSlots; ++s) {
            if (!slots[s].enabled) continue;
            int used = 0;
            for (const auto& e : slots[s].examples) {
                if (used >= kMaxExamplesPerSlot || modelCount >= kMaxModel) break;
                if (int(e.size()) != kFeatDim) continue;
                bool finite = true;
                for (float f : e) if (!std::isfinite(f)) finite = false;
                if (!finite) continue;
                std::copy(e.begin(), e.end(), modelX.begin() + size_t(modelCount) * kFeatDim);
                modelSlot[size_t(modelCount)] = s;
                for (int d = 0; d < kFeatDim; ++d) m[d] += e[size_t(d)];
                ++modelCount; ++used;
            }
        }
        if (modelCount == 0) return;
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
};

TriggerEngine::TriggerEngine() : impl(new Impl) { impl->configure(48000.0, 512); }
TriggerEngine::~TriggerEngine() { delete impl; }

void TriggerEngine::prepare(double sampleRate, int maxBlockSize) { impl->configure(sampleRate, maxBlockSize); }
void TriggerEngine::reset() { impl->resetState(); }

void TriggerEngine::armTraining(int slot) { impl->training = (slot >= 0 && slot < kMaxTriggerSlots) ? slot : -1; }
int TriggerEngine::trainingSlot() const { return impl->training; }
int TriggerEngine::examplesIn(int slot) const { return (slot >= 0 && slot < kMaxTriggerSlots) ? int(slots[slot].examples.size()) : 0; }
void TriggerEngine::clearSlot(int slot) { if (slot >= 0 && slot < kMaxTriggerSlots) slots[slot].examples.clear(); }

int TriggerEngine::latencySamples() const { return impl->post; }
int TriggerEngine::lastFired() const { return impl->lastFired.load(); }
float TriggerEngine::lastConfidence() const { return impl->lastConf.load(); }

void TriggerEngine::allNotesOff(MidiOut& out, int sampleOffset) {
    for (auto& p : impl->pend)
        if (p.active) { out.push_back(MidiEvent::noteOff(sampleOffset, p.ch, p.note)); p.active = false; }
}

void TriggerEngine::process(const float* x, int n, MidiOut& out) {
    Impl& m = *impl;
    if (!x || n <= 0) return;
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
        const float s = std::isfinite(x[i]) ? x[i] : 0.f;
        m.ring[size_t(t & m.ringMask)] = s;
        if (detStep(dp, m.det, s) && !m.capturing) {
            m.capturing = true;
            m.capStart = t - m.pre;
            m.capEnd = t + m.post;   // exclusive
        }
        if (m.capturing && t == m.capEnd - 1) {
            m.capturing = false;
            float peak = 0.f;
            for (int k = 0; k < m.win; ++k) {
                const float v = m.ring[size_t((m.capStart + k) & m.ringMask)];
                m.winBuf[size_t(k)] = v;
                if (k >= m.pre) peak = std::max(peak, std::fabs(v));
            }
            m.computeFeatures(m.winBuf.data(), m.scratch, m.feat.data());
            if (m.training >= 0) {
                auto& ex = slots[m.training].examples;
                if (int(ex.size()) < kMaxExamplesPerSlot) ex.push_back(m.feat);   // training mode: bounded allocation
            } else {
                m.ensureModel(slots);
                float sim = 0.f;
                const int slot = m.classify(m.feat.data(), sim);
                if (slot >= 0) {
                    m.lastConf.store(sim);
                    if (sim >= settings.minMatch) {
                        const int note = std::min(127, std::max(0, slots[slot].note));
                        int vel = std::min(127, std::max(1, settings.fixedVelocity));
                        if (settings.dynamicVelocity) {
                            const float db = 20.f * std::log10(std::max(peak, 1e-9f));
                            const float lo = settings.gateDb, hi = -3.f;
                            const float u = hi > lo ? std::min(1.f, std::max(0.f, (db - lo) / (hi - lo))) : 1.f;
                            vel = int(std::lround(20.f + u * 107.f));
                        }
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
    std::vector<float> w(size_t(m.win), 0.f), f(kFeatDim, 0.f);
    if (!x || n <= 0) return f;
    // Run the same onset detector (fresh state, as after silence) to find the onset exactly as the live path would.
    const DetParams dp = m.detParams(settings);
    DetState st;
    int onset = 0;
    for (int i = 0; i < n; ++i) {
        const float s = std::isfinite(x[i]) ? x[i] : 0.f;
        if (detStep(dp, st, s)) { onset = i; break; }
    }
    for (int k = 0; k < m.win; ++k) {
        const int idx = onset - m.pre + k;
        if (idx >= 0 && idx < n) w[size_t(k)] = std::isfinite(x[idx]) ? x[idx] : 0.f;
    }
    Scratch sc; sc.resize(m.fftN);
    m.computeFeatures(w.data(), sc, f.data());
    return f;
}

// ---- persistence ----
// VOXTRIG 1 <dim> <numSlots>
// slot <index> <note> <enabled> <numExamples> <nameLen>:<name bytes>
// <dim floats>   (one line per example)
// end
std::string TriggerEngine::serialize() const {
    std::ostringstream os;
    os.imbue(std::locale::classic());
    os.precision(9);
    os << kMagic << ' ' << kFormatVersion << ' ' << kFeatDim << ' ' << kMaxTriggerSlots << '\n';
    for (int s = 0; s < kMaxTriggerSlots; ++s) {
        const TriggerSlot& sl = slots[s];
        int cnt = 0;
        for (const auto& e : sl.examples) if (int(e.size()) == kFeatDim && cnt < kMaxExamplesPerSlot) ++cnt;
        os << "slot " << s << ' ' << sl.note << ' ' << (sl.enabled ? 1 : 0) << ' ' << cnt << ' '
           << sl.name.size() << ':' << sl.name << '\n';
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
    if (magic != kMagic || ver != kFormatVersion || dim != kFeatDim || ns < 0 || ns > kMaxTriggerSlots) return false;
    TriggerSlot tmp[kMaxTriggerSlots];
    bool seen[kMaxTriggerSlots] = {};
    for (int k = 0; k < ns; ++k) {
        std::string tag; int idx = -1, note = -1, en = -1, cnt = -1;
        if (!(is >> tag >> idx >> note >> en >> cnt) || tag != "slot") return false;
        if (idx < 0 || idx >= kMaxTriggerSlots || seen[idx]) return false;
        if (note < 0 || note > 127 || (en != 0 && en != 1) || cnt < 0 || cnt > kMaxExamplesPerSlot) return false;
        long long nameLen = -1; char colon = 0;
        if (!(is >> nameLen) || nameLen < 0 || nameLen > 256) return false;
        if (!is.get(colon) || colon != ':') return false;
        std::string name(size_t(nameLen), '\0');
        if (nameLen > 0 && !is.read(&name[0], std::streamsize(nameLen))) return false;
        TriggerSlot sl;
        sl.name = name; sl.note = note; sl.enabled = en == 1;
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
    return true;
}

} // namespace vox
