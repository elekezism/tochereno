#include "vox/NoteTracker.h"
#include <algorithm>
#include <cmath>

namespace vox {

namespace detail {
int chordNotes(int note, int root, Scale scale, const ChordSettings& cs, int* out, int maxOut);   // Chords.cpp
}

namespace {
constexpr int kMedianLen = 5;
constexpr int kMaxSounding = 16;
constexpr float kReleaseMs = 15.0f;         // unvoiced/gated this long -> note off
constexpr float kAssistDeadZone = 0.30f;    // semitones (soft knee)
constexpr float kAssistSmoothMs = 40.0f;
constexpr int kBendCentre = 8192;
constexpr int kBendMinStep = 8;             // half of a 16-unit step
// Onset guards for notes that start from silence (found with tests/test_realism.cpp):
//  * Confidence: noise-excited formant ringing (breath, "t"/"s" aspiration before a vowel) gives YIN estimates at
//    F1-ish frequencies with confidence 0.55..0.7; real voicing passes 0.75 within a few ms. A note from silence
//    therefore needs at least kOnsetConfidence (or minConfidence if higher). Held notes keep minConfidence.
//  * Ambiguity: a scooped onset that sits between two allowed notes (e.g. G# in C major, > kAmbiguousSemis from
//    the snapped note) must be stable for minNoteMs instead of onsetMs, so the transitional neighbour is not sent.
constexpr float kOnsetConfidence = 0.75f;
constexpr float kAmbiguousSemis = 0.6f;
// Note timing in real singing (round 4, measured with tests/test_realism.cpp; F1@50 0.66 -> 0.81 in total):
//  * Scoop wait: singers start notes flat and scoop up. A note from silence is snapped from p + bias, where the bias
//    starts at scoopBiasCents (default 25 cents) and decays linearly to 0 over kScoopDecayMs after the first voiced
//    estimate. A candidate that only the bias selects (the plain pitch still snaps lower) is never committed: the
//    tracker waits for the pitch to rise into it. So a scoop does not first send the scale neighbour below, and a
//    genuinely sharp lower note is sent once the bias has decayed (a 30-cent-sharp note waits ~8 ms extra; 45
//    cents ~32 ms). Tried first: a persistent bias (snap from p + 25 cents and keep that note): F1 0.816 instead of
//    0.811, but a note sung 30 cents sharp then flashes the note above first.
//  * Glide commit (NoteSettings::glideDetect): a legato change normally needs minNoteMs of stable pitch after the
//    hysteresis point, which put changes 30-50 ms after the glide midpoint. A change is committed after only
//    kGlideCommitMs when the pitch moves continuously (no hop-to-hop step > kGlideJumpSemis over the last
//    kSlopeLen hops, so octave / sub-harmonic jumps never qualify), is within kGlideSettleSemis of the new note's
//    centre, the 20 ms linear extrapolation (kGlidePredictMs) still snaps to the same note (a glide passing
//    through a note on its way to a farther one does not stop there), and the interval is <= kGlideMaxSemis.
//    Downward glides additionally need the held note to be >= kGlideMinAgeMs old: right after an onset the pitch
//    often dips (the scoop of a consonant onset), which must not become a note.
//  Tried and reverted: onset slope extrapolation (more transitional notes: the scoop is flat for 20-40 ms first)
//  and a level-envelope "tail" rule (a change after the held note's level fell >= 6..15 dB below its peak and
//  rose again used onset rules): +3 matches but +3..5 octave errors and more ghosts in the reverberant cases.
constexpr int kSlopeLen = 6;                // hops in the pitch-slope fit / continuity check
constexpr float kScoopDecayMs = 40.0f;
constexpr float kGlideSettleSemis = 0.4f;
constexpr float kGlideCommitMs = 5.0f;
constexpr float kGlidePredictMs = 20.0f;
constexpr float kGlidePredictMax = 0.6f;    // semitones
constexpr float kGlideJumpSemis = 0.15f;    // per hop (~2.7 ms): 56 semitones/s
constexpr int kGlideMaxSemis = 7;
constexpr float kGlideMinAgeMs = 60.0f;

float median(const float* v, int n) {
    float t[kMedianLen];
    for (int i = 0; i < n; ++i) t[i] = v[i];
    for (int i = 1; i < n; ++i) {   // insertion sort (n <= 5)
        const float v = t[i];
        int j = i - 1;
        while (j >= 0 && t[j] > v) { t[j + 1] = t[j]; --j; }
        t[j + 1] = v;
    }
    return (n & 1) ? t[n / 2] : 0.5f * (t[n / 2 - 1] + t[n / 2]);
}

float piecewise(float x, float a, float b, float c) {   // 0 -> a, 0.5 -> b, 1 -> c
    x = std::clamp(x, 0.0f, 1.0f);
    return x <= 0.5f ? a + (b - a) * (x * 2.0f) : b + (c - b) * ((x - 0.5f) * 2.0f);
}
} // namespace

float stickinessToHysteresisCents(float s) { return piecewise(s, 10.0f, 40.0f, 90.0f); }
float stickinessToMinNoteMs(float s)       { return piecewise(s, 15.0f, 35.0f, 80.0f); }
float stickinessToAssistDeadZone(float s)  { return piecewise(s, 0.10f, kAssistDeadZone, 0.55f); }

struct NoteTracker::State {
    double hopSamples = 128.0;
    double now = 0.0;             // running time in samples (estimate clock)

    float med[kMedianLen] = {};
    int medN = 0, medPos = 0;
    float hist[kSlopeLen] = {};   // recent raw MIDI pitch (voiced hops), ring
    int histN = 0, histPos = 0;

    int held = -1;                // sung (un-shifted, snapped) note being held
    int outNote = -1;             // held + octave shift
    int sounding[kMaxSounding] = {};
    int soundingCh[kMaxSounding] = {};
    int nSounding = 0;

    double onsetStart = -1.0;     // first voiced estimate of the current onset from silence (scoop bias decay)
    double heldSince = 0.0;       // estimate clock at the held note's onset
    int cand = -1;
    double candStart = 0.0;
    float candMaxDb = -120.0f;

    double unvoicedSince = -1.0;

    int lastBend = kBendCentre;
    int bendCh[2] = {1, 1};       // channels the current note bends on
    int nBendCh = 0;
    float bendSmooth = 0.0f;

    void clear() { *this = State(); }
};

NoteTracker::NoteTracker() : st(new State) {}
NoteTracker::~NoteTracker() { delete st; }

void NoteTracker::prepare(double sampleRate) {
    sr = sampleRate > 0 ? sampleRate : 48000.0;
    reset();
}

void NoteTracker::reset() {
    st->clear();
    st->hopSamples = std::max(1.0, std::round(sr / 375.0));
    current = -1;
    pitch = 0.0f;
}

bool NoteTracker::chordsAvailable() const {
    return vox::chordsAvailable(settings.scale, settings.customMask);
}

uint16_t NoteTracker::activeMask() const {
    if (forceChromatic || !settings.keyLock) return kChromaticMask;
    return effectiveMask(settings.scale, settings.root, settings.customMask);
}

void NoteTracker::allNotesOff(MidiOut& out, int off) {
    State& s = *st;
    for (int i = 0; i < s.nSounding; ++i) out.push_back(MidiEvent::noteOff(off, s.soundingCh[i], s.sounding[i]));
    s.nSounding = 0;
    if (s.lastBend != kBendCentre) {
        for (int i = 0; i < s.nBendCh; ++i) out.push_back(MidiEvent::pitchBend(off, s.bendCh[i], kBendCentre));
        s.lastBend = kBendCentre;
    }
    s.held = s.outNote = s.cand = -1;
    s.bendSmooth = 0.0f;
    current = -1;
}

void NoteTracker::process(const std::vector<PitchTracker::Estimate>& est, MidiOut& out) {
    State& s = *st;
    const NoteSettings& cfg = settings;
    const int ch = std::clamp(cfg.channel, 1, 16);
    const float stick = (cfg.stickiness < 0.0f && instrumentMode) ? kInstrumentStickiness : cfg.stickiness;
    const float hystCents = stick >= 0.0f ? stickinessToHysteresisCents(stick) : cfg.hysteresisCents;
    const float minNoteMs = stick >= 0.0f ? stickinessToMinNoteMs(stick) : cfg.minNoteMs;
    const float onsetMs = std::min(std::max(0.0f, cfg.onsetMs), minNoteMs);
    const uint16_t snapMask = (forceChromatic || !cfg.keyLock) ? kChromaticMask
                                                               : effectiveMask(cfg.scale, cfg.root, cfg.customMask);

    auto releaseAll = [&](int off) {
        for (int i = 0; i < s.nSounding; ++i) out.push_back(MidiEvent::noteOff(off, s.soundingCh[i], s.sounding[i]));
        s.nSounding = 0;
    };

    int prevOff = -1;
    for (const auto& e : est) {
        // Advance the estimate clock (hop size learned from in-block spacing).
        if (prevOff >= 0 && e.sampleOffset > prevOff) s.hopSamples = double(e.sampleOffset - prevOff);
        prevOff = e.sampleOffset;
        s.now += s.hopSamples;
        const double hopSec = s.hopSamples / sr;

        const float needConf = s.held < 0 ? std::max(cfg.minConfidence, kOnsetConfidence) : cfg.minConfidence;
        const bool voiced = e.hz > 0.0f && e.confidence >= needConf && e.rmsDb >= cfg.gateDb;
        if (!voiced) {
            s.medN = 0; s.medPos = 0;
            s.histN = 0; s.histPos = 0;
            s.onsetStart = -1.0;
            s.cand = -1;
            pitch = 0.0f;
            if (s.held >= 0) {
                if (s.unvoicedSince < 0) s.unvoicedSince = s.now;
                if (s.now - s.unvoicedSince >= kReleaseMs * 1e-3 * sr) {
                    releaseAll(e.sampleOffset);
                    s.held = s.outNote = -1;
                    current = -1;
                }
            }
            continue;
        }
        s.unvoicedSince = -1.0;

        // Short median smoothing of the fractional MIDI pitch.
        s.med[s.medPos] = hzToMidi(e.hz);
        s.medPos = (s.medPos + 1) % kMedianLen;
        s.medN = std::min(s.medN + 1, kMedianLen);
        const float p = median(s.med, s.medN);
        pitch = p;
        // Pitch slope (semitones per second): least-squares line through the last kSlopeLen raw values, each
        // clamped to +-1 semitone of the median so a single octave/sub-harmonic jump does not dominate.
        s.hist[s.histPos] = s.med[(s.medPos + kMedianLen - 1) % kMedianLen];
        s.histPos = (s.histPos + 1) % kSlopeLen;
        s.histN = std::min(s.histN + 1, kSlopeLen);
        float slope = 0.0f;
        if (s.histN >= 3) {
            const int n = s.histN;
            double sx = 0, sy = 0, sxx = 0, sxy = 0;
            for (int k = 0; k < n; ++k) {
                const float y = std::clamp(s.hist[(s.histPos - n + k + 2 * kSlopeLen) % kSlopeLen], p - 1.0f, p + 1.0f);
                sx += k; sy += y; sxx += double(k) * k; sxy += double(k) * y;
            }
            const double den = n * sxx - sx * sx;
            if (den > 0) slope = float((n * sxy - sx * sy) / den / hopSec);
        }
        const bool fresh = s.held < 0;
        if (fresh && s.onsetStart < 0) s.onsetStart = s.now;
        const float scoop = (fresh && !instrumentMode) ? std::clamp(cfg.scoopBiasCents, 0.0f, 45.0f) * 0.01f *
                                        float(std::clamp(1.0 - (s.now - s.onsetStart) / (double(kScoopDecayMs) * 1e-3 * sr), 0.0, 1.0))
                                  : 0.0f;
        const float onsetP = p + scoop;

        // Quantise (key lock) with hysteresis around the held note.
        int c = snapToScale(fresh ? onsetP : p, snapMask, s.held);
        if (!fresh && c != s.held) {
            // Must pass the midpoint between the notes by hysteresisCents/2.
            const float need = 0.5f * float(std::abs(c - s.held)) + 0.5f * hystCents * 0.01f;
            if (std::fabs(p - float(s.held)) <= need) c = s.held;
        }

        if (c == s.held) {
            s.cand = -1;
        } else {
            if (c != s.cand) { s.cand = c; s.candStart = s.now; s.candMaxDb = e.rmsDb; }
            else s.candMaxDb = std::max(s.candMaxDb, e.rmsDb);

            // Stability: the first frame of a candidate counts as one hop. A note after silence only
            // needs onsetMs (fast attack); a change between notes needs minNoteMs.
            const bool ambiguous = std::fabs((fresh ? onsetP : p) - float(c)) > kAmbiguousSemis;
            float needMs = (fresh && !ambiguous) ? onsetMs : minNoteMs;
            // Scoop wait: the note above is only "predicted" by the bias; never commit it until the pitch itself
            // gets there (or the bias has decayed and the lower note takes over).
            if (fresh && snapToScale(p, snapMask, -1) != c) needMs = 1e9f;
            if (!fresh && cfg.glideDetect && s.histN == kSlopeLen && std::abs(c - s.held) <= kGlideMaxSemis &&
                std::fabs(p - float(c)) <= kGlideSettleSemis &&
                (c > s.held || s.now - s.heldSince >= double(kGlideMinAgeMs) * 1e-3 * sr)) {
                bool smooth = true;
                for (int k = 1; k < kSlopeLen && smooth; ++k) {
                    const float a = s.hist[(s.histPos - k + 2 * kSlopeLen) % kSlopeLen];
                    const float b = s.hist[(s.histPos - k - 1 + 2 * kSlopeLen) % kSlopeLen];
                    smooth = std::fabs(a - b) <= kGlideJumpSemis;
                }
                const float ahead = p + std::clamp(slope * kGlidePredictMs * 1e-3f, -kGlidePredictMax, kGlidePredictMax);
                if (smooth && snapToScale(ahead, snapMask, c) == c) needMs = std::min(needMs, kGlideCommitMs);
            }
            if (s.now - s.candStart + s.hopSamples >= double(needMs) * 1e-3 * sr) {
                const int off = e.sampleOffset;
                releaseAll(off);                                   // legato: off then on, same offset
                if (s.lastBend != kBendCentre)
                    for (int i = 0; i < s.nBendCh; ++i) out.push_back(MidiEvent::pitchBend(off, s.bendCh[i], kBendCentre));
                s.lastBend = kBendCentre;
                s.bendSmooth = 0.0f;

                int vel = std::clamp(cfg.fixedVelocity, 1, 127);
                if (cfg.dynamicVelocity) {
                    const float t = std::clamp((s.candMaxDb + 50.0f) / 44.0f, 0.0f, 1.0f);
                    vel = std::clamp(int(std::lround(30.0f + t * 97.0f)), 1, 127);
                }
                s.held = c;
                s.heldSince = s.now;
                s.outNote = std::clamp(c + 12 * std::clamp(cfg.octaveShift, -3, 3), 0, 127);

                // Chords: resolve a custom mask to its built-in scale (F29); unavailable -> melody only.
                Scale chordScale = forceChromatic ? Scale::Chromatic : cfg.scale;
                int chordRoot = cfg.root;
                bool chords = cfg.chordsOn;
                if (chords && chordScale == Scale::Custom)
                    chords = matchBuiltinScale(cfg.customMask, cfg.root, chordScale, chordRoot);
                const int chordCh = (cfg.chords.channel >= 1 && cfg.chords.channel <= 16) ? cfg.chords.channel : ch;
                const bool split = chords && chordCh != ch;

                auto add = [&](int note, int channel) {
                    if (s.nSounding < kMaxSounding) { s.sounding[s.nSounding] = note; s.soundingCh[s.nSounding] = channel; ++s.nSounding; }
                };
                if (!chords || (split && cfg.chords.playMelodyNote)) add(s.outNote, ch);
                if (chords) {
                    int tmp[kMaxSounding];
                    const int n = detail::chordNotes(s.outNote, chordRoot, chordScale, cfg.chords, tmp, kMaxSounding - 1);
                    for (int i = 0; i < n; ++i) add(tmp[i], chordCh);
                }
                for (int i = 0; i < s.nSounding; ++i) out.push_back(MidiEvent::noteOn(off, s.soundingCh[i], s.sounding[i], vel));

                // Bend channels for this note (F24).
                s.nBendCh = 0;
                if (!split) s.bendCh[s.nBendCh++] = ch;
                else {
                    if (cfg.bendTarget != BendTarget::Chords) s.bendCh[s.nBendCh++] = ch;
                    if (cfg.bendTarget != BendTarget::Melody) s.bendCh[s.nBendCh++] = chordCh;
                }

                current = s.outNote;
                s.cand = -1;
                continue;   // bend follows from the next estimate on
            }
        }

        // Pitch bend relative to the held note.
        if (cfg.bend != BendMode::Off && s.held >= 0) {
            const float dev = p - float(s.held);
            float v;
            if (cfg.bend == BendMode::Exact) {
                v = dev;
            } else {
                const float dz = stick >= 0.0f ? stickinessToAssistDeadZone(stick) : kAssistDeadZone;
                const float dz2 = dz * dz;
                const float shaped = dev * (dev * dev) / (dev * dev + dz2);   // soft-knee pull to 0
                const float a = float(std::exp(-hopSec / (kAssistSmoothMs * 1e-3)));
                s.bendSmooth = a * s.bendSmooth + (1.0f - a) * shaped;
                v = s.bendSmooth;
            }
            const float range = float(std::max(1, cfg.bendRangeSemis));
            const int b = std::clamp(kBendCentre + int(std::lround(v / range * 8192.0f)), 0, 16383);
            if (std::abs(b - s.lastBend) >= kBendMinStep) {
                for (int i = 0; i < s.nBendCh; ++i) out.push_back(MidiEvent::pitchBend(e.sampleOffset, s.bendCh[i], b));
                s.lastBend = b;
            }
        }
    }
}

// ---------------------------------------------------------------------------------------------
// KeyDetector: template matching over all 7-note built-in scales x 12 roots.

namespace {

inline int pcOf(int n) { return ((n % 12) + 12) % 12; }

// Template for scale `s` rooted at C: 1 on scale notes, 0 elsewhere, plus tonic/fifth/third weight.
void scaleTemplate(Scale s, double* t) {
    const uint16_t m = scaleMask(s, 0);
    for (int k = 0; k < 12; ++k) t[k] = (m >> k) & 1 ? 1.0 : 0.0;
    t[0] += 1.0;
    if ((m >> 7) & 1) t[7] += 0.5;
    if ((m >> 4) & 1) t[4] += 0.35;
    else if ((m >> 3) & 1) t[3] += 0.35;
}

// Tie-breaking prior between modes of one note set (added to the correlation).
double scalePrior(Scale s) {
    switch (s) {
        case Scale::Major: case Scale::NaturalMinor: return 0.02;
        case Scale::HarmonicMinor: case Scale::Dorian: case Scale::Mixolydian: return 0.01;
        default: return 0.0;
    }
}

double pearson(const double* h, const double* prof, int rot) {
    double mh = 0, mp = 0;
    for (int i = 0; i < 12; ++i) { mh += h[i]; mp += prof[i]; }
    mh /= 12; mp /= 12;
    double num = 0, dh = 0, dp = 0;
    for (int i = 0; i < 12; ++i) {
        const double a = h[(i + rot) % 12] - mh, b = prof[i] - mp;
        num += a * b; dh += a * a; dp += b * b;
    }
    const double den = std::sqrt(dh * dp);
    return den > 0 ? num / den : 0.0;
}

constexpr int kMaxCandidates = kNumBuiltinScales * 12;
} // namespace

bool KeyDetector::isCandidate(Scale s) {
    return int(s) >= 0 && int(s) < kNumBuiltinScales && scaleSteps(s).size() == 7;
}

void KeyDetector::reset() { for (double& v : hist) v = 0.0; }

void KeyDetector::addNote(int midiNote, float durationSec) {
    if (midiNote < 0 || !(durationSec > 0)) return;
    hist[midiNote % 12] += durationSec;
}

int KeyDetector::distinctNotes(float minSec) const {
    int n = 0;
    for (double v : hist) if (v >= double(minSec) && v > 0) ++n;
    return n;
}

int KeyDetector::rank(KeyCandidate* out, int maxOut) const {
    if (maxOut <= 0) return 0;
    double total = 0;
    for (double v : hist) total += v;
    if (total <= 0) return 0;
    KeyCandidate all[kMaxCandidates];
    double key[kMaxCandidates];
    int n = 0;
    double t[12];
    for (int si = 0; si < kNumBuiltinScales; ++si) {
        const Scale sc = Scale(si);
        if (!isCandidate(sc)) continue;
        scaleTemplate(sc, t);
        for (int r = 0; r < 12; ++r) {
            const double c = pearson(hist, t, r);
            all[n].root = r; all[n].scale = sc; all[n].score = float(c);
            key[n] = c + scalePrior(sc);
            ++n;
        }
    }
    // Selection of the top maxOut (stable: earlier scale/root wins ties).
    const int m = std::min(maxOut, n);
    for (int i = 0; i < m; ++i) {
        int b = i;
        for (int j = i + 1; j < n; ++j) if (key[j] > key[b] + 1e-12) b = j;
        if (b != i) {
            // rotate [i, b] right by one to keep stability
            const KeyCandidate kc = all[b]; const double kk = key[b];
            for (int j = b; j > i; --j) { all[j] = all[j - 1]; key[j] = key[j - 1]; }
            all[i] = kc; key[i] = kk;
        }
        out[i] = all[i];
    }
    return m;
}

void KeyDetector::bestScale(int& root, Scale& scale, float& confidence) const {
    root = 0; scale = Scale::Major; confidence = 0.0f;
    KeyCandidate c;
    if (rank(&c, 1) == 1) {
        root = c.root; scale = c.scale;
        confidence = std::clamp(c.score, 0.0f, 1.0f);
    }
}

void KeyDetector::best(int& root, bool& minor, float& confidence) const {
    Scale sc;
    bestScale(root, sc, confidence);
    const uint16_t m = scaleMask(sc, 0);
    minor = !((m >> 4) & 1) && ((m >> 3) & 1);
}

// ---------------------------------------------------------------------------------------------
// NoteCollector

void NoteCollector::clear() { for (auto& h : hist) h.store(0.0f, std::memory_order_relaxed); }

void NoteCollector::start() { clear(); active.store(true); }

void NoteCollector::addNote(int midiNote, float sec) {
    if (midiNote < 0 || !(sec > 0)) return;
    auto& h = hist[pcOf(midiNote)];
    h.store(h.load(std::memory_order_relaxed) + sec, std::memory_order_relaxed);
}

float NoteCollector::seconds(int pitchClass) const { return hist[pcOf(pitchClass)].load(std::memory_order_relaxed); }

uint16_t NoteCollector::mask() const {
    uint16_t m = 0;
    for (int k = 0; k < 12; ++k) if (hist[k].load(std::memory_order_relaxed) >= kMinSec) m |= uint16_t(1u << k);
    return m;
}

void NoteCollector::suggestion(int& root, Scale& scale, int& distance) const {
    const uint16_t m = mask();
    root = 0; scale = Scale::Major; distance = maskSize(m);
    if (!m) return;
    float w[12];
    for (int k = 0; k < 12; ++k) w[k] = hist[k].load(std::memory_order_relaxed);
    int bestD = 1 << 20; bool best7 = false; float bestW = -1.0f;
    for (int si = 0; si < kNumBuiltinScales; ++si) {
        const Scale sc = Scale(si);
        const bool is7 = scaleSteps(sc).size() == 7;
        for (int r = 0; r < 12; ++r) {
            if (sc == Scale::Chromatic && r > 0) break;
            const int d = maskDistance(m, scaleMask(sc, r));
            const float wt = w[r] + 0.5f * w[(r + 7) % 12];   // time on the root (and its fifth)
            bool better = false;
            if (d != bestD) better = d < bestD;
            else if (is7 != best7) better = is7;
            else better = wt > bestW + 1e-6f;
            if (better) { bestD = d; best7 = is7; bestW = wt; root = r; scale = sc; }
        }
    }
    distance = bestD;
}

int NoteCollector::suggestedRoot() const { int r; Scale s; int d; suggestion(r, s, d); return r; }
Scale NoteCollector::suggestedScale() const { int r; Scale s; int d; suggestion(r, s, d); return s; }

} // namespace vox
