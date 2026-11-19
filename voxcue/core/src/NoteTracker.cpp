#include "vox/NoteTracker.h"
#include <algorithm>
#include <cmath>

namespace vox {

namespace detail {
int chordNotes(int note, int root, Scale scale, const ChordSettings& cs, int* out, int maxOut);   // Chords.cpp
}

namespace {
constexpr int kMedianLen = 5;
constexpr int kMaxSounding = 8;
constexpr float kReleaseMs = 15.0f;         // unvoiced/gated this long -> note off
constexpr float kAssistDeadZone = 0.30f;    // semitones (soft knee)
constexpr float kAssistSmoothMs = 40.0f;
constexpr int kBendCentre = 8192;
constexpr int kBendMinStep = 8;             // half of a 16-unit step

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
} // namespace

struct NoteTracker::State {
    double hopSamples = 128.0;
    double now = 0.0;             // running time in samples (estimate clock)

    float med[kMedianLen] = {};
    int medN = 0, medPos = 0;

    int held = -1;                // sung (un-shifted, snapped) note being held
    int outNote = -1;             // held + octave shift
    int sounding[kMaxSounding] = {};
    int nSounding = 0;
    int soundingChannel = 1;

    int cand = -1;
    double candStart = 0.0;
    float candMaxDb = -120.0f;

    double unvoicedSince = -1.0;

    int lastBend = kBendCentre;
    int bendChannel = 1;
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

void NoteTracker::allNotesOff(MidiOut& out, int off) {
    State& s = *st;
    for (int i = 0; i < s.nSounding; ++i) out.push_back(MidiEvent::noteOff(off, s.soundingChannel, s.sounding[i]));
    s.nSounding = 0;
    if (s.lastBend != kBendCentre) {
        out.push_back(MidiEvent::pitchBend(off, s.bendChannel, kBendCentre));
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

    auto releaseAll = [&](int off) {
        for (int i = 0; i < s.nSounding; ++i) out.push_back(MidiEvent::noteOff(off, s.soundingChannel, s.sounding[i]));
        s.nSounding = 0;
    };

    int prevOff = -1;
    for (const auto& e : est) {
        // Advance the estimate clock (hop size learned from in-block spacing).
        if (prevOff >= 0 && e.sampleOffset > prevOff) s.hopSamples = double(e.sampleOffset - prevOff);
        prevOff = e.sampleOffset;
        s.now += s.hopSamples;
        const double hopSec = s.hopSamples / sr;

        const bool voiced = e.hz > 0.0f && e.confidence >= cfg.minConfidence && e.rmsDb >= cfg.gateDb;
        if (!voiced) {
            s.medN = 0; s.medPos = 0;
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

        // Quantise (key lock) with hysteresis around the held note.
        int c = cfg.keyLock ? snapToScale(p, cfg.root, cfg.scale, s.held)
                            : std::clamp(int(std::lround(p)), 0, 127);
        if (s.held >= 0 && c != s.held) {
            // Must pass the midpoint between the notes by hysteresisCents/2.
            const float need = 0.5f * float(std::abs(c - s.held)) + 0.5f * cfg.hysteresisCents * 0.01f;
            if (std::fabs(p - float(s.held)) <= need) c = s.held;
        }

        if (c == s.held) {
            s.cand = -1;
        } else {
            if (c != s.cand) { s.cand = c; s.candStart = s.now; s.candMaxDb = e.rmsDb; }
            else s.candMaxDb = std::max(s.candMaxDb, e.rmsDb);

            // Stability: the first frame of a candidate counts as one hop.
            if (s.now - s.candStart + s.hopSamples >= cfg.minNoteMs * 1e-3 * sr) {
                const int off = e.sampleOffset;
                releaseAll(off);                                   // legato: off then on, same offset
                if (cfg.bend != BendMode::Off && s.lastBend != kBendCentre) {
                    out.push_back(MidiEvent::pitchBend(off, ch, kBendCentre));
                }
                s.lastBend = kBendCentre;
                s.bendChannel = ch;
                s.bendSmooth = 0.0f;

                int vel = std::clamp(cfg.fixedVelocity, 1, 127);
                if (cfg.dynamicVelocity) {
                    const float t = std::clamp((s.candMaxDb + 50.0f) / 44.0f, 0.0f, 1.0f);
                    vel = std::clamp(int(std::lround(30.0f + t * 97.0f)), 1, 127);
                }
                s.held = c;
                s.outNote = std::clamp(c + 12 * std::clamp(cfg.octaveShift, -3, 3), 0, 127);
                s.soundingChannel = ch;
                if (cfg.chordsOn) {
                    s.nSounding = detail::chordNotes(s.outNote, cfg.root, cfg.scale, cfg.chords, s.sounding, kMaxSounding);
                } else {
                    s.sounding[0] = s.outNote;
                    s.nSounding = 1;
                }
                for (int i = 0; i < s.nSounding; ++i) out.push_back(MidiEvent::noteOn(off, ch, s.sounding[i], vel));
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
                const float dz2 = kAssistDeadZone * kAssistDeadZone;
                const float shaped = dev * (dev * dev) / (dev * dev + dz2);   // soft-knee pull to 0
                const float a = float(std::exp(-hopSec / (kAssistSmoothMs * 1e-3)));
                s.bendSmooth = a * s.bendSmooth + (1.0f - a) * shaped;
                v = s.bendSmooth;
            }
            const float range = float(std::max(1, cfg.bendRangeSemis));
            const int b = std::clamp(kBendCentre + int(std::lround(v / range * 8192.0f)), 0, 16383);
            if (std::abs(b - s.lastBend) >= kBendMinStep) {
                out.push_back(MidiEvent::pitchBend(e.sampleOffset, s.bendChannel, b));
                s.lastBend = b;
            }
        }
    }
}

// ---------------------------------------------------------------------------------------------
// KeyDetector: Krumhansl-Kessler profiles, Pearson correlation against the pitch-class histogram.

namespace {
constexpr double kMajorProfile[12] = {6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88};
constexpr double kMinorProfile[12] = {6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17};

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
} // namespace

void KeyDetector::reset() { for (double& v : hist) v = 0.0; }

void KeyDetector::addNote(int midiNote, float durationSec) {
    if (midiNote < 0 || !(durationSec > 0)) return;
    hist[midiNote % 12] += durationSec;
}

void KeyDetector::best(int& root, bool& minor, float& confidence) const {
    root = 0; minor = false; confidence = 0.0f;
    double total = 0;
    for (double v : hist) total += v;
    if (total <= 0) return;
    double bestR = -2.0;
    for (int r = 0; r < 12; ++r) {
        const double cMaj = pearson(hist, kMajorProfile, r);
        const double cMin = pearson(hist, kMinorProfile, r);
        if (cMaj > bestR) { bestR = cMaj; root = r; minor = false; }
        if (cMin > bestR) { bestR = cMin; root = r; minor = true; }
    }
    confidence = float(std::clamp(bestR, 0.0, 1.0));
}

} // namespace vox
