// Realism tests: VoxCue against a procedural "real-ish" voice instead of clean harmonic tones.
//
// Everything is generated in-test (deterministic, no data files, no espeak at run time):
//   * Voice: Rosenberg/LF-style glottal flow derivative with per-period jitter and shimmer, aspiration (breath) noise
//     gated by the glottal cycle, a 5-formant cascade (male / female formant tables, smoothed vowel transitions),
//     consonants (l, m: voiced murmurs; t, d: closure + burst + aspiration; s: sibilance), singer behaviour
//     (onset scoop, portamento between legato notes, delayed vibrato with rate wobble, per-note intonation error).
//   * Beatbox: lip kick ("B"), "K" snare, "ts" hat and tongue click with random level / tilt / decay / tuning.
//   * Room + mic chain: Schroeder reverb (4 combs + 2 allpasses), white mic noise, 50 Hz hum (+150/250 Hz),
//     DC offset, level automation (+-18 dB) and hard clipping.
// Metrics (printed as tables):
//   * Pitch: note-level precision / recall / F1 (pitch must match exactly, onset within 50 ms, one-to-one), octave
//     errors, mean signed / absolute onset error (latency-compensated by Engine::latencySamples(), as a DAW would),
//     short "ghost" notes (< 60 ms) and false notes on hum/noise only.
//   * Triggers: accuracy, misses, false triggers (doubles + spurious), velocity vs. level.
//   * Vowels: share of voiced analysis blocks in which the target vowel's likeness dominates.
// Set VOXCUE_REALISM_DUMP=<dir> to also write every scenario as a WAV (plus trigger training folders usable with
// `voxcue-cli --train-dir <dir>/train`).
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

#include "TestUtil.h"
#include "../tools/VoxIO.h"
#include "vox/Calibration.h"
#include "vox/Engine.h"

using namespace vox;

namespace {
constexpr double kPi = 3.14159265358979323846;
const char* g_dump = nullptr;

// Portable deterministic RNG (mt19937 output is specified by the standard; distributions are not).
struct Rng {
    std::mt19937 g;
    explicit Rng(unsigned s) : g(s) {}
    double uni() { return (g() + 0.5) / 4294967296.0; }
    double range(double a, double b) { return a + (b - a) * uni(); }
    double noise() { return 2.0 * uni() - 1.0; }
    double gauss() { return std::sqrt(-2.0 * std::log(uni())) * std::cos(2 * kPi * uni()); }
    int irange(int a, int b) { return a + int(g() % unsigned(b - a + 1)); }
};

struct Biquad {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    static Biquad make(int type, double f, double q, double sr) {   // 0 LP, 1 HP, 2 BP (0 dB peak)
        Biquad b;
        f = std::min(f, 0.45 * sr);
        const double w = 2 * kPi * f / sr, c = std::cos(w), al = std::sin(w) / (2 * q), a0 = 1 + al;
        if (type == 0) { b.b0 = (1 - c) / 2; b.b1 = 1 - c; b.b2 = (1 - c) / 2; }
        else if (type == 1) { b.b0 = (1 + c) / 2; b.b1 = -(1 + c); b.b2 = (1 + c) / 2; }
        else { b.b0 = al; b.b1 = 0; b.b2 = -al; }
        b.b0 /= a0; b.b1 /= a0; b.b2 /= a0; b.a1 = -2 * c / a0; b.a2 = (1 - al) / a0;
        return b;
    }
    double run(double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
};

// ------------------------------------------------------------------------------------------------ voice synthesis
struct Formants { double f[5]; };
// Approximate adult formants (Peterson & Barney / Hillenbrand style). /o/ is "oh", /e/ is "eh".
Formants vowelFormants(char v, bool female) {
    struct Row { char v; Formants m, f; };
    static const Row rows[] = {
        {'a', {{730, 1090, 2440, 3400, 4300}}, {{850, 1220, 2810, 3800, 4700}}},
        {'e', {{530, 1840, 2480, 3500, 4300}}, {{610, 2330, 2990, 4000, 4800}}},
        {'i', {{270, 2290, 3010, 3600, 4400}}, {{310, 2790, 3310, 4200, 5000}}},
        {'o', {{500, 870, 2450, 3400, 4300}}, {{540, 930, 2750, 3800, 4700}}},
        {'u', {{300, 870, 2240, 3400, 4300}}, {{370, 950, 2670, 3800, 4700}}},
        {'l', {{360, 1300, 2700, 3500, 4300}}, {{400, 1500, 2900, 3900, 4700}}},
        {'m', {{260, 1100, 2400, 3400, 4300}}, {{290, 1300, 2700, 3800, 4700}}},
    };
    for (const auto& r : rows) if (r.v == v) return female ? r.f : r.m;
    return female ? rows[0].f : rows[0].m;
}

struct Singer {
    bool female = false;
    double oq = 0.6;            // open quotient
    double jitter = 0.006;      // per-period period std (fraction)
    double shimmer = 0.05;      // per-period amplitude std (fraction)
    double breath = 0.05;       // aspiration level relative to voicing
    double vibCents = 35, vibHz = 5.5, vibDelay = 0.25;
    double scoopCents = 60;     // notes from silence start this flat
    double intonationCents = 12;// per-note intonation error (std)
    double glideSec = 0.10;     // portamento time between legato notes
};

struct VoiceSynth {
    double sr;
    Singer s;
    Rng r;
    std::vector<float> out;
    // state
    double phase = 0, jit = 1, shim = 1, prevFlow = 0, amp = 0, vibPh = 0, vibRate = 5.5, curMidi = 48;
    double F[5] = {700, 1200, 2500, 3500, 4300};
    double y1[5] = {}, y2[5] = {};
    Biquad aspHp, fricHp1, fricHp2;
    VoiceSynth(double rate, const Singer& sg, unsigned seed) : sr(rate), s(sg), r(seed) {
        aspHp = Biquad::make(1, 400, 0.7, sr);
        vibRate = s.vibHz;
    }
    static double flow(double ph, double oq) {
        const double tp = 0.62 * oq, tn = oq - tp;
        if (ph < tp) return 0.5 * (1 - std::cos(kPi * ph / tp));
        if (ph < oq) return std::cos(0.5 * kPi * (ph - tp) / tn);
        return 0.0;
    }
    double formantCascade(double x) {
        for (int k = 0; k < 5; ++k) {
            const double bw = (k == 0 ? 70 : k == 1 ? 90 : k == 2 ? 130 : 180 + 40 * (k - 3)) * (s.female ? 1.15 : 1.0);
            const double f = std::min(F[k], 0.45 * sr);
            const double rr = std::exp(-kPi * bw / sr), a1 = -2 * rr * std::cos(2 * kPi * f / sr), a2 = rr * rr;
            const double y = (1 + a1 + a2) * x - a1 * y1[k] - a2 * y2[k];
            y2[k] = y1[k]; y1[k] = y; x = y;
        }
        return x;
    }
    // One segment. Pitch glides from the current pitch to `midi` over `glide` s (smoothstep); amplitude moves from the
    // current value to `level` over `att` s and (if rel > 0) fades to 0 over the last `rel` s. `fric`: 0 none, 1 burst
    // (HP 3.5 kHz, 8 ms decay), 2 sibilance (HP 6 kHz, sustained). `noteT0` = time since the note began (vibrato).
    void seg(double dur, double midi, double glide, double level, double att, double rel, const Formants& fm,
             double voicing, double asp, int fric, double fricAmp, double noteT0) {
        const int n = int(dur * sr);
        const double m0 = curMidi, a0 = amp;
        if (fric == 1) { fricHp1 = Biquad::make(1, 3500, 0.7, sr); fricHp2 = Biquad::make(1, 3500, 0.7, sr); }
        if (fric == 2) { fricHp1 = Biquad::make(1, 6000, 0.7, sr); fricHp2 = Biquad::make(1, 5000, 0.7, sr); }
        const double fa = 1.0 - std::exp(-1.0 / (0.015 * sr));   // formant smoothing (15 ms)
        for (int i = 0; i < n; ++i) {
            const double t = i / sr;
            const double u = glide > 0 ? std::min(1.0, t / glide) : 1.0;
            curMidi = m0 + (midi - m0) * u * u * (3 - 2 * u);
            amp = att > 0 && t < att ? a0 + (level - a0) * t / att : level;
            if (rel > 0 && t > dur - rel) amp = level * std::max(0.0, (dur - t) / rel);
            for (int k = 0; k < 5; ++k) F[k] += fa * (fm.f[k] - F[k]);
            // vibrato with rate wobble, ramping in after vibDelay
            vibRate += 0.0005 * (s.vibHz - vibRate) + 0.002 * r.noise();
            vibPh += 2 * kPi * vibRate / sr;
            const double nt = noteT0 + t;
            const double vd = s.vibCents * std::clamp((nt - s.vibDelay) / 0.25, 0.0, 1.0);
            const double cents = vd * std::sin(vibPh);
            const double f0 = midiToHz(float(curMidi)) * std::pow(2.0, cents / 1200.0);
            // glottal source
            const double dph = f0 * jit / sr;
            phase += dph;
            if (phase >= 1.0) {
                phase -= 1.0;
                jit = 1.0 + s.jitter * r.gauss();
                shim = std::max(0.2, 1.0 + s.shimmer * r.gauss());
            }
            const double g = flow(phase, s.oq);
            const double dg = (g - prevFlow) / dph;
            prevFlow = g;
            const double voicedSrc = 0.08 * dg * shim * voicing;
            const double breathSrc = aspHp.run(r.noise()) * (s.breath * voicing * (0.3 + g) + asp);
            double y = formantCascade(amp * (voicedSrc + breathSrc));
            if (fric) {
                const double e = fric == 1 ? std::exp(-t / 0.008) : std::min(1.0, t / 0.02) * std::min(1.0, (dur - t) / 0.02);
                y += fricAmp * e * fricHp2.run(fricHp1.run(r.noise()));
            }
            out.push_back(float(y));
        }
    }
    void rest(double dur) { seg(dur, curMidi, 0, 0, 0.01, 0, vowelFormants('a', s.female), 0, 0, 0, 0, 0); }
};

struct NoteSpec { int midi; double dur; bool legato; char vowel; char cons; double gainDb; };
struct RefNote { int midi; double on, off; };

struct Phrase {
    std::vector<float> x;
    std::vector<float> gain;    // per-sample level automation (linear)
    std::vector<RefNote> ref;
};

Phrase singPhrase(double sr, const Singer& sg, const std::vector<NoteSpec>& notes, unsigned seed) {
    VoiceSynth v(sr, sg, seed);
    Rng r(seed * 7 + 1);
    Singer sg_note = sg;
    Phrase p;
    std::vector<std::pair<size_t, double>> gainPts;
    v.rest(0.3);
    for (size_t i = 0; i < notes.size(); ++i) {
        const NoteSpec& n = notes[i];
        const bool legato = n.legato && i > 0;
        const bool nextLegato = i + 1 < notes.size() && notes[i + 1].legato;
        const double target = n.midi + sg.intonationCents / 100.0 * r.gauss() * 0.5;
        sg_note.scoopCents = sg.scoopCents * r.range(0.25, 1.0);   // singers scoop by varying amounts
        sg_note.glideSec = sg.glideSec * r.range(0.6, 1.2);
        const Formants fv = vowelFormants(n.vowel, sg.female);
        double refOn;
        gainPts.push_back({v.out.size(), n.gainDb});
        if (legato) {
            refOn = double(v.out.size()) / sr + sg_note.glideSec / 2;
            v.seg(n.dur, target, sg_note.glideSec, 1.0, 0.03, nextLegato ? 0 : 0.05, fv, 1, 0, 0, 0, 0.0);
        } else {
            if (i > 0) v.rest(r.range(0.06, 0.18));
            v.curMidi = target - sg_note.scoopCents / 100.0;
            double t0 = 0;
            const double start = double(v.out.size()) / sr;
            refOn = start;
            switch (n.cons) {
            case 'l': case 'm':
                v.seg(0.05, target - sg_note.scoopCents / 200.0, 0.05, n.cons == 'l' ? 0.45 : 0.3, 0.02, 0, vowelFormants(n.cons, sg.female), 1, 0, 0, 0, 0);
                t0 = 0.05;
                break;
            case 't':
                v.rest(0.03);
                v.seg(0.035, target - sg_note.scoopCents / 100.0, 0, 0.0, 0.0, 0, fv, 0, 0, 1, 0.25, 0);
                v.seg(0.025, target - sg_note.scoopCents / 100.0, 0, 0.5, 0.005, 0, fv, 0, 0.6, 0, 0, 0);
                refOn = double(v.out.size()) / sr;
                break;
            case 'd':
                v.seg(0.012, target - sg_note.scoopCents / 100.0, 0, 0.0, 0.0, 0, fv, 0, 0, 1, 0.1, 0);
                refOn = double(v.out.size()) / sr;
                break;
            case 's':
                v.seg(0.09, target - sg_note.scoopCents / 100.0, 0, 0.0, 0.0, 0, fv, 0, 0, 2, 0.12, 0);
                refOn = double(v.out.size()) / sr;
                break;
            default: break;
            }
            v.seg(n.dur, target, 0.08, 1.0, 0.03, nextLegato ? 0 : 0.05, fv, 1, 0, 0, 0, t0);
        }
        p.ref.push_back({n.midi, refOn, double(v.out.size()) / sr});
    }
    v.rest(0.4);
    p.x = std::move(v.out);
    // normalise: voiced RMS ~ -20 dBFS before level automation
    double e = 0;
    size_t cnt = 0;
    for (float s : p.x) if (std::fabs(s) > 1e-4) { e += double(s) * s; ++cnt; }
    const double g = cnt ? std::pow(10.0, -20.0 / 20.0) / std::sqrt(e / double(cnt)) : 1.0;
    for (auto& s : p.x) s = float(s * g);
    // level automation, 30 ms smoothing between notes
    p.gain.assign(p.x.size(), 1.0f);
    double cur = gainPts.empty() ? 0 : gainPts[0].second, tgt = cur;
    size_t k = 0;
    const double a = 1.0 - std::exp(-1.0 / (0.03 * sr));
    for (size_t i = 0; i < p.x.size(); ++i) {
        while (k < gainPts.size() && gainPts[k].first <= i) tgt = gainPts[k++].second;
        cur += a * (tgt - cur);
        p.gain[i] = float(std::pow(10.0, cur / 20.0));
    }
    return p;
}

// ------------------------------------------------------------------------------------------------ room / mic chain
struct Chain {
    double drrDb = 100;         // direct-to-reverberant ratio (dry RMS / wet RMS); >= 100 = no reverb
    double rt60 = 0.6;
    double noiseDb = -100;      // white noise RMS dBFS
    double humDb = -100;        // 50 Hz hum RMS dBFS (+ -6 dB 150 Hz, -12 dB 250 Hz)
    double dc = 0;
    double driveDb = 0;         // gain before the clipper
    double clip = 2.0;          // hard clip level (>= 1 = no clipping beyond full scale)
};

void applyChain(std::vector<float>& x, const std::vector<float>* gain, const Chain& c, double sr, unsigned seed) {
    if (gain) for (size_t i = 0; i < x.size(); ++i) x[i] *= (*gain)[i];
    if (c.drrDb < 100) {
        const double combMs[4] = {29.7, 37.1, 41.1, 43.7}, apMs[2] = {5.0, 1.7};
        std::vector<std::vector<double>> comb(4), ap(2);
        size_t ci[4] = {}, ai[2] = {};
        double cg[4], lp[4] = {};
        for (int k = 0; k < 4; ++k) {
            comb[size_t(k)].assign(size_t(combMs[k] * 1e-3 * sr), 0.0);
            cg[k] = std::pow(10.0, -3.0 * combMs[k] * 1e-3 / c.rt60);
        }
        for (int k = 0; k < 2; ++k) ap[size_t(k)].assign(size_t(apMs[k] * 1e-3 * sr), 0.0);
        const size_t pre = size_t(0.012 * sr);
        std::vector<double> d(pre + 1, 0.0);
        size_t di = 0;
        const size_t tail = size_t(c.rt60 * 0.5 * sr);
        x.resize(x.size() + tail, 0.0f);
        std::vector<float> wet(x.size(), 0.0f);
        for (size_t i = 0; i < x.size(); ++i) {
            const double in = d[di];
            d[di] = x[i];
            di = (di + 1) % d.size();
            double s = 0;
            for (int k = 0; k < 4; ++k) {
                auto& b = comb[size_t(k)];
                const double y = b[ci[k]];
                lp[k] = 0.7 * y + 0.3 * lp[k];                    // damping
                b[ci[k]] = in + cg[k] * lp[k];
                ci[k] = (ci[k] + 1) % b.size();
                s += y;
            }
            for (int k = 0; k < 2; ++k) {
                auto& b = ap[size_t(k)];
                const double z = b[ai[k]], v = s + 0.7 * z;
                b[ai[k]] = v;
                ai[k] = (ai[k] + 1) % b.size();
                s = z - 0.7 * v;
            }
            wet[i] = float(s);
        }
        double ed = 0, ew = 0;
        for (size_t i = 0; i < x.size(); ++i) { ed += double(x[i]) * x[i]; ew += double(wet[i]) * wet[i]; }
        const double g = ew > 0 ? std::sqrt(ed / ew) * std::pow(10.0, -c.drrDb / 20.0) : 0.0;
        for (size_t i = 0; i < x.size(); ++i) x[i] = float(x[i] + g * wet[i]);
    }
    Rng r(seed);
    const double nA = std::pow(10.0, c.noiseDb / 20.0) * std::sqrt(3.0);   // uniform: RMS = A / sqrt(3)
    const double hA = std::pow(10.0, c.humDb / 20.0) * std::sqrt(2.0);
    const double drive = std::pow(10.0, c.driveDb / 20.0);
    for (size_t i = 0; i < x.size(); ++i) {
        const double t = double(i) / sr;
        double v = x[i] * drive;
        v += nA * r.noise();
        v += hA * (std::sin(2 * kPi * 50 * t) + 0.5 * std::sin(2 * kPi * 150 * t + 0.3) + 0.25 * std::sin(2 * kPi * 250 * t + 1.1));
        v += c.dc;
        x[i] = float(std::clamp(v, -c.clip, c.clip));
    }
}

void dumpWav(const std::string& name, const std::vector<float>& x, double sr) {
    if (!g_dump) return;
    voxio::writeWav(std::string(g_dump) + "/" + name + ".wav", x, int(sr), 32);
}

// ------------------------------------------------------------------------------------------------ engine helpers
struct AbsEv { int64_t t; MidiEvent e; };

std::vector<AbsEv> runEngine(Engine& e, const std::vector<float>& x, unsigned seed, int minB = 64, int maxB = 512) {
    std::vector<AbsEv> all;
    MidiOut blk;
    Rng r(seed);
    size_t pos = 0;
    while (pos < x.size()) {
        const int n = int(std::min<size_t>(size_t(r.irange(minB, maxB)), x.size() - pos));
        blk.clear();
        e.process(x.data() + pos, n, blk);
        for (const auto& m : blk) all.push_back({int64_t(pos) + m.sampleOffset, m});
        pos += size_t(n);
    }
    blk.clear();
    e.allNotesOff(blk, 0);
    for (const auto& m : blk) all.push_back({int64_t(x.size()), m});
    return all;
}

bool isOn(const MidiEvent& e) { return (e.status & 0xF0) == 0x90 && e.data2 > 0; }
bool isOff(const MidiEvent& e) { return (e.status & 0xF0) == 0x80 || ((e.status & 0xF0) == 0x90 && e.data2 == 0); }

struct DetNote { int midi; double on, off; int vel; };

std::vector<DetNote> extractNotes(const std::vector<AbsEv>& evs, int channel, double sr, double latencySec) {
    std::vector<DetNote> v;
    std::vector<int> open(128, -1);
    for (const auto& a : evs) {
        if ((a.e.status & 0x0F) != channel - 1) continue;
        const double t = double(a.t) / sr - latencySec;
        if (isOn(a.e)) { open[a.e.data1] = int(v.size()); v.push_back({a.e.data1, t, -1, a.e.data2}); }
        else if (isOff(a.e) && open[a.e.data1] >= 0) { v[size_t(open[a.e.data1])].off = t; open[a.e.data1] = -1; }
    }
    return v;
}

struct PitchScore {
    int ref = 0, det = 0, matched = 0, octave = 0, ghosts = 0;
    double onsetMean = 0, onsetAbs = 0;
    double precision() const { return det ? double(matched) / det : 1.0; }
    double recall() const { return ref ? double(matched) / ref : 1.0; }
    double f1() const { const double p = precision(), r = recall(); return p + r > 0 ? 2 * p * r / (p + r) : 0; }
};

PitchScore scoreNotes(const std::vector<RefNote>& ref, const std::vector<DetNote>& det, double tol = 0.050) {
    PitchScore s;
    s.ref = int(ref.size());
    s.det = int(det.size());
    std::vector<bool> used(det.size(), false), refHit(ref.size(), false);
    double sum = 0, sumAbs = 0;
    for (size_t i = 0; i < ref.size(); ++i) {
        int best = -1;
        double bd = 1e9;
        for (size_t j = 0; j < det.size(); ++j) {
            if (used[j] || det[j].midi != ref[i].midi) continue;
            const double d = std::fabs(det[j].on - ref[i].on);
            if (d <= tol && d < bd) { bd = d; best = int(j); }
        }
        if (best >= 0) {
            used[size_t(best)] = true; refHit[i] = true; ++s.matched;
            sum += det[size_t(best)].on - ref[i].on; sumAbs += bd;
        }
    }
    for (size_t i = 0; i < ref.size(); ++i) {
        if (refHit[i]) continue;
        for (size_t j = 0; j < det.size(); ++j) {
            if (used[j]) continue;
            const int d = det[j].midi - ref[i].midi;
            if (d != 0 && d % 12 == 0 && std::fabs(det[j].on - ref[i].on) <= tol) { ++s.octave; used[j] = true; break; }
        }
    }
    for (const auto& d : det) if (d.off >= 0 && d.off - d.on < 0.060) ++s.ghosts;
    s.onsetMean = s.matched ? 1000.0 * sum / s.matched : 0;
    s.onsetAbs = s.matched ? 1000.0 * sumAbs / s.matched : 0;
    return s;
}

// Random C-major melody within [lo, hi] (MIDI), vowels/consonants/legato mixed.
std::vector<NoteSpec> makeMelody(Rng& r, int lo, int hi, int count, double legatoProb, double levelSpreadDb = 0) {
    std::vector<int> pool;
    for (int m = lo; m <= hi; ++m) if (inScale(m, 0, Scale::Major)) pool.push_back(m);
    std::vector<NoteSpec> v;
    int idx = int(pool.size() / 2), prev = -1;
    const char vowels[] = {'a', 'e', 'i', 'o', 'u'};
    const char cons[] = {0, 'l', 'd', 't', 'm', 's', 'l', 0};
    for (int i = 0; i < count; ++i) {
        do { idx = std::clamp(idx + r.irange(-3, 3), 0, int(pool.size()) - 1); } while (pool[size_t(idx)] == prev);
        prev = pool[size_t(idx)];
        NoteSpec n;
        n.midi = prev;
        n.dur = r.range(0.22, 0.55);
        n.legato = r.uni() < legatoProb;
        n.vowel = vowels[r.irange(0, 4)];
        n.cons = cons[r.irange(0, 7)];
        n.gainDb = levelSpreadDb > 0 ? r.range(-levelSpreadDb, levelSpreadDb) : 0.0;
        v.push_back(n);
    }
    return v;
}

// ------------------------------------------------------------------------------------------------ pitch scenarios
struct PitchCase {
    const char* name;
    double sr;
    bool female;
    int lo, hi;
    double legato;
    double vibCents;
    double levelSpread;
    Chain chain;
    float stickiness;     // < 0 = default settings
    double minF1, minF1at100;
    int maxOctave;
    VoiceRange preset;    // matching VoiceRange preset (second table)
};

struct CaseRun { PitchScore s, s100; double latMs = 0; };

CaseRun runPitchCase(const Phrase& p, double sr, float stickiness, VoiceRange range, unsigned seed, bool verbose) {
    Engine e;
    e.notes.settings.scale = Scale::Major;
    e.notes.settings.root = 0;
    e.notes.settings.stickiness = stickiness;
    e.voiceRange = range;
    e.prepare(sr, 512);
    auto evs = runEngine(e, p.x, seed);
    CaseRun r;
    r.latMs = 1000.0 * e.latencySamples() / sr;
    auto det = extractNotes(evs, 1, sr, double(e.latencySamples()) / sr);
    r.s = scoreNotes(p.ref, det);
    r.s100 = scoreNotes(p.ref, det, 0.100);
    if (verbose) {
        for (const auto& n : p.ref) std::printf("   ref %3d %7.3f-%7.3f\n", n.midi, n.on, n.off);
        for (const auto& n : det) std::printf("   det %3d %7.3f-%7.3f v%d\n", n.midi, n.on, n.off, n.vel);
    }
    return r;
}

void addScore(PitchScore& t, const PitchScore& s) {
    t.ref += s.ref; t.det += s.det; t.matched += s.matched; t.octave += s.octave; t.ghosts += s.ghosts;
    t.onsetMean += s.onsetMean * s.matched;   // summed, divided by matched when printed
}

// ------------------------------------------------------------------------------------------------ instruments (F51)
// Plucked string (bass guitar, E1..A2: 41..110 Hz): 10 harmonics with 1/h amplitudes, higher harmonics decaying
// faster, 2 ms attack, the pluck starting 7 cents sharp and settling within ~30 ms; half the notes are muted
// before the next pluck, half are hammer-ons (the new pitch starts at once at 60 % level).
// Bowed string (G3..A5: 196..880 Hz): 15-harmonic sawtooth-like tone, 40 ms bow attack, bow noise, delayed
// 20-cent vibrato, legato changes with a 15 ms finger slide (reference onset = slide midpoint).
Phrase instrumentPhrase(double sr, bool plucked, unsigned seed) {
    Rng r(seed);
    std::vector<int> pool;
    const int lo = plucked ? 28 : 55, hi = plucked ? 45 : 81;
    for (int m = lo; m <= hi; ++m) if (inScale(m, 0, Scale::Major)) pool.push_back(m);
    Phrase p;
    std::vector<double> y(size_t(0.3 * sr), 0.0);
    double ph[16] = {};
    double curMidi = pool[pool.size() / 2], vibPh = 0;
    int idx = int(pool.size() / 2), prev = -1;
    Biquad bowHp = Biquad::make(1, 2000, 0.7, sr);
    for (int k = 0; k < 24; ++k) {
        do { idx = std::clamp(idx + r.irange(-3, 3), 0, int(pool.size()) - 1); } while (pool[size_t(idx)] == prev);
        prev = pool[size_t(idx)];
        const double dur = r.range(0.25, 0.5);
        const bool legato = k > 0 && r.uni() < 0.5;
        if (!legato && k > 0) y.insert(y.end(), size_t(r.range(0.05, 0.15) * sr), 0.0);
        const double from = curMidi, to = prev + 0.06 * r.gauss();
        const double start = double(y.size()) / sr;
        const double slide = plucked || !legato ? 0.0 : 0.015;
        p.ref.push_back({prev, start + slide / 2, start + dur});
        const double amp0 = legato ? 0.6 : 1.0;
        const int n = int(dur * sr);
        for (int i = 0; i < n; ++i) {
            const double t = i / sr;
            double m = to;
            if (slide > 0 && t < slide) { const double u = t / slide; m = from + (to - from) * u * u * (3 - 2 * u); }
            double cents = plucked ? 7.0 * std::exp(-t / 0.01) : 0.0;
            if (!plucked) { vibPh += 2 * kPi * 6.0 / sr; cents += 20.0 * std::clamp((t - 0.15) / 0.1, 0.0, 1.0) * std::sin(vibPh); }
            const double f = midiToHz(float(m)) * std::pow(2.0, cents / 1200.0);
            double v = 0;
            const int nh = plucked ? 10 : 15;
            for (int h = 1; h <= nh; ++h) {
                ph[h] += 2 * kPi * h * f / sr;
                if (h * f > 0.45 * sr) continue;
                double a = 1.0 / h;
                if (plucked) a *= std::exp(-t * (1.5 + 0.8 * h));
                v += a * std::sin(ph[h]);
            }
            double env;
            if (plucked) env = amp0 * std::min(1.0, t / 0.002);
            else env = legato ? 1.0 : std::min(1.0, t / 0.04);
            env *= std::min(1.0, (dur - t) / 0.01);
            v *= env;
            if (!plucked) v += 0.02 * env * bowHp.run(r.noise());
            y.push_back(0.25 * v);
        }
        curMidi = to;
    }
    y.insert(y.end(), size_t(0.4 * sr), 0.0);
    p.x.assign(y.begin(), y.end());
    return p;
}

void runInstrumentScenarios() {
    std::printf("\n-- instruments (F51): VoiceRange::Full vs ::Instrument (24 notes each, C major) --\n");
    std::printf("%-26s %-10s %6s %6s %6s %4s %6s %6s %7s\n", "scenario", "range", "lat ms", "F1", "F1@100", "oct", "ghost", "on ms", "live ms");
    struct ICase { const char* name; bool plucked; Chain chain; double minF1, minF1at100; };
    Chain dry; dry.noiseDb = -70;
    Chain room; room.drrDb = 12; room.rt60 = 0.5; room.noiseDb = -66;
    const ICase cases[] = {
        {"plucked bass 41-110 Hz", true,  dry,  0.90, 0.90},
        {"bowed lead 196-880 Hz",  false, room, 0.85, 0.90},
    };
    unsigned seed = 700;
    for (const auto& c : cases) {
        ++seed;
        const double sr = 48000;
        Phrase p = instrumentPhrase(sr, c.plucked, seed);
        applyChain(p.x, nullptr, c.chain, sr, seed);
        dumpWav(std::string("instrument_") + std::to_string(seed), p.x, sr);
        CaseRun res[2];
        for (int k = 0; k < 2; ++k) {
            const VoiceRange vr = k ? VoiceRange::Instrument : VoiceRange::Full;
            res[k] = runPitchCase(p, sr, -1.0f, vr, seed, false);
            const CaseRun& q = res[k];
            std::printf("%-26s %-10s %6.1f %6.2f %6.2f %4d %6d %6.1f %7.1f\n", k ? "" : c.name, voiceRangeName(vr), q.latMs, q.s.f1(),
                        q.s100.f1(), q.s.octave, q.s.ghosts, q.s.onsetMean, q.s.onsetMean + q.latMs);
        }
        CHECK(res[1].s.f1() >= c.minF1);
        CHECK(res[1].s100.f1() >= c.minF1at100);
        CHECK(res[1].s.f1() >= res[0].s.f1());
        CHECK(res[1].s.octave == 0);
    }
}

void runPitchScenarios() {
    std::printf("\n== Pitch -> notes (C major, key-locked; onset tolerance 50 ms, latency-compensated) ==\n");
    std::printf("%-26s %5s %5s %5s %6s %6s %6s %6s %4s %6s %6s %6s %7s\n", "scenario", "ref", "det", "match", "prec", "recall", "F1",
                "F1@100", "oct", "ghost", "on ms", "|on|ms", "live ms");
    Chain dry;
    Chain dyn; dyn.drrDb = 12; dyn.rt60 = 0.6; dyn.noiseDb = -66;         // dynamic mic close up in a room
    Chain cond; cond.drrDb = 3; cond.rt60 = 0.8; cond.noiseDb = -62;      // condenser at arm's length, untreated room
    Chain dirty; dirty.humDb = -36; dirty.dc = 0.08; dirty.noiseDb = -58;
    Chain clipped; clipped.driveDb = 16; clipped.clip = 0.5; clipped.noiseDb = -66;
    Chain all; all.drrDb = 10; all.rt60 = 0.7; all.humDb = -40; all.dc = 0.05; all.noiseDb = -60; all.driveDb = 10; all.clip = 0.7;
    // Thresholds are set a little below the measured values (see the table printed by this test) so that the test
    // guards against regressions; F1@100 (note correctness with relaxed timing) is the main quality bar, F1@50 also
    // reflects the delay of legato changes. Round 4 (glide commit + scoop wait) raised every F1@50 row; the
    // thresholds were raised with it (round-3 values in brackets in docs/parity-matrix.md).
    // "live ms" = mean onset delay without delay compensation (on ms + analysis window): what a live player hears.
    using VR = VoiceRange;
    const PitchCase cases[] = {
        {"baritone dry",            48000, false, 45, 57, 0.0, 30, 0,  dry,     -1, 0.85, 0.90, 0, VR::Baritone},
        {"tenor legato+vibrato",    48000, false, 48, 67, 0.6, 55, 0,  dry,     -1, 0.80, 0.86, 1, VR::Tenor},
        {"  same, stickiness 0",    48000, false, 48, 67, 0.6, 55, 0,  dry,     0.0f, 0.65, 0.68, 1, VR::Tenor},
        {"bass 80-165 Hz",          48000, false, 40, 52, 0.3, 35, 0,  dry,     -1, 0.95, 0.95, 1, VR::Bass},
        {"soprano to 600 Hz",       48000, true,  62, 74, 0.3, 45, 0,  dry,     -1, 0.85, 0.88, 1, VR::Soprano},
        {"alto, dynamic mic room",  48000, true,  55, 72, 0.3, 40, 0,  dyn,     -1, 0.76, 0.88, 1, VR::Alto},
        {"alto, condenser room",    48000, true,  55, 72, 0.3, 40, 0,  cond,    -1, 0.58, 0.78, 3, VR::Alto},
        {"baritone hum+DC+noise",   48000, false, 45, 60, 0.3, 35, 0,  dirty,   -1, 0.77, 0.90, 1, VR::Baritone},
        {"tenor clipped +16 dB",    48000, false, 48, 64, 0.3, 35, 0,  clipped, -1, 0.86, 0.88, 1, VR::Tenor},
        {"level changes +-18 dB",   48000, false, 45, 62, 0.3, 35, 18, dry,     -1, 0.80, 0.88, 1, VR::Baritone},
        {"female everything 44.1k", 44100, true,  57, 74, 0.4, 45, 12, all,     -1, 0.58, 0.78, 2, VR::Alto},
        {"male everything",         48000, false, 43, 62, 0.4, 45, 12, all,     -1, 0.60, 0.74, 2, VR::Baritone},
    };
    const bool verbose = std::getenv("VOXCUE_REALISM_VERBOSE") != nullptr;
    unsigned seed = 100;
    PitchScore total, total100, totalP, totalP100;
    double liveSum = 0, liveSumP = 0;
    std::vector<std::string> presetRows;
    for (const auto& c : cases) {
        ++seed;
        Rng r(seed);
        Singer sg;
        sg.female = c.female;
        sg.oq = c.female ? 0.7 : 0.6;
        sg.breath = c.female ? 0.08 : 0.05;
        sg.vibCents = c.vibCents;
        auto mel = makeMelody(r, c.lo, c.hi, 40, c.legato, c.levelSpread);
        Phrase p = singPhrase(c.sr, sg, mel, seed);
        if (c.levelSpread > 0) {   // force the extremes into every run
            for (size_t i = 0; i < p.gain.size(); ++i) {
                const double frac = double(i) / double(p.gain.size());
                if (frac < 0.25) p.gain[i] = float(std::pow(10.0, -c.levelSpread / 20.0) * p.gain[i] / std::max(1e-6f, p.gain[i]));
                else if (frac > 0.75) p.gain[i] = float(std::pow(10.0, (c.levelSpread - 6) / 20.0));
            }
        }
        applyChain(p.x, &p.gain, c.chain, c.sr, seed);
        dumpWav(std::string("pitch_") + std::to_string(seed), p.x, c.sr);
        const CaseRun f = runPitchCase(p, c.sr, c.stickiness, VoiceRange::Full, seed, verbose);
        const PitchScore& s = f.s;
        std::printf("%-26s %5d %5d %5d %6.2f %6.2f %6.2f %6.2f %4d %6d %6.1f %6.1f %7.1f\n", c.name, s.ref, s.det, s.matched, s.precision(),
                    s.recall(), s.f1(), f.s100.f1(), s.octave, s.ghosts, s.onsetMean, s.onsetAbs, s.onsetMean + f.latMs);
        CHECK(s.f1() >= c.minF1);
        CHECK(f.s100.f1() >= c.minF1at100);
        CHECK(s.octave <= c.maxOctave);
        addScore(total, s); addScore(total100, f.s100);
        liveSum += (s.onsetMean + f.latMs) * s.matched;

        const CaseRun q = runPitchCase(p, c.sr, c.stickiness, c.preset, seed, false);
        char row[200];
        std::snprintf(row, sizeof row, "%-26s %-10s %6.1f %6.2f %6.2f %4d %6d %6.1f %7.1f", c.name, voiceRangeName(c.preset), q.latMs,
                      q.s.f1(), q.s100.f1(), q.s.octave, q.s.ghosts, q.s.onsetMean, q.s.onsetMean + q.latMs);
        presetRows.push_back(row);
        CHECK(q.latMs < f.latMs || c.preset == VoiceRange::Full);
        CHECK(q.s100.f1() >= c.minF1at100 - 0.06);   // a matching preset must not cost note correctness
        CHECK(q.s.octave <= c.maxOctave);
        addScore(totalP, q.s); addScore(totalP100, q.s100);
        liveSumP += (q.s.onsetMean + q.latMs) * q.s.matched;
    }
    std::printf("%-26s %5d %5d %5d %6.2f %6.2f %6.2f %6.2f %4d %6d %6.1f %6s %7.1f\n", "TOTAL", total.ref, total.det, total.matched, total.precision(),
                total.recall(), total.f1(), total100.f1(), total.octave, total.ghosts, total.onsetMean / std::max(1, total.matched), "",
                liveSum / std::max(1, total.matched));
    CHECK(total.f1() >= 0.78);           // round 3: 0.66
    CHECK(total100.f1() >= 0.86);        // round 3: 0.88
    CHECK(total.ghosts <= 63);           // round 3: 63 (glide commit must not add transitional notes)
    CHECK(total.octave <= 2);            // round 3: 2

    std::printf("\n-- same takes with the matching VoiceRange preset (shorter analysis window) --\n");
    std::printf("%-26s %-10s %6s %6s %6s %4s %6s %6s %7s\n", "scenario", "preset", "lat ms", "F1", "F1@100", "oct", "ghost", "on ms", "live ms");
    for (const auto& row : presetRows) std::printf("%s\n", row.c_str());
    std::printf("%-26s %-10s %6s %6.2f %6.2f %4d %6d %6.1f %7.1f\n", "TOTAL", "", "", totalP.f1(), totalP100.f1(), totalP.octave, totalP.ghosts,
                totalP.onsetMean / std::max(1, totalP.matched), liveSumP / std::max(1, totalP.matched));
    CHECK(totalP100.f1() >= 0.86);
    CHECK(totalP.octave <= 2);
    CHECK(liveSumP / std::max(1, totalP.matched) < liveSum / std::max(1, total.matched) - 5.0);   // presets answer faster live

    runInstrumentScenarios();

    // False notes on room noise only (no singing): hum + DC + mic noise, and a breathy unvoiced "hhh".
    {
        const double sr = 48000;
        std::vector<float> x(size_t(6 * sr), 0.0f);
        Chain c; c.humDb = -36; c.dc = 0.1; c.noiseDb = -55;
        applyChain(x, nullptr, c, sr, 77);
        Engine e;
        e.prepare(sr, 256);
        auto det = extractNotes(runEngine(e, x, 5), 1, sr, 0);
        std::printf("%-26s false notes: %zu\n", "hum -36 dB + DC + noise", det.size());
        CHECK(det.empty());
        // breath: aspiration only, formant filtered, 3 x 0.6 s
        Singer sg;
        VoiceSynth v(sr, sg, 3);
        v.rest(0.2);
        for (int k = 0; k < 3; ++k) { v.seg(0.6, 50, 0, 1.0, 0.05, 0.1, vowelFormants('a', false), 0, 0.5, 0, 0, 0); v.rest(0.3); }
        double pk = 0;
        for (float s : v.out) pk = std::max(pk, double(std::fabs(s)));
        for (auto& s : v.out) s = float(s * 0.3 / pk);
        dumpWav("breath", v.out, sr);
        Engine e2;
        e2.prepare(sr, 256);
        auto det2 = extractNotes(runEngine(e2, v.out, 6), 1, sr, 0);
        std::printf("%-26s false notes: %zu\n", "breath 'hhh' (-10 dBFS pk)", det2.size());
        if (std::getenv("VOXCUE_REALISM_VERBOSE"))
            for (const auto& n : det2) std::printf("   breath note %d %.3f-%.3f\n", n.midi, n.on, n.off);
        CHECK(det2.size() <= 4);
    }
}

// ------------------------------------------------------------------------------------------------ triggers
enum Hit { kKick = 0, kSnare, kHat, kClick, kNumHits };
const char* kHitNames[kNumHits] = {"kick", "snare", "hat", "click"};
const int kHitNotes[kNumHits] = {36, 38, 42, 75};

std::vector<float> beatboxHit(Hit h, Rng& r, double sr, double levelDb) {
    const double lvl = std::pow(10.0, (levelDb + r.range(-5, 5)) / 20.0);
    const double tune = r.range(0.85, 1.15), decay = r.range(0.75, 1.3);
    std::vector<float> y;
    auto len = [&](double s) { y.assign(size_t(s * sr), 0.0f); };
    if (h == kKick) {   // lip "B": low thump with pitch drop + lowpassed plosive burst
        len(0.20);
        Biquad lp = Biquad::make(0, 700 * tune, 0.7, sr);
        double ph = 0;
        for (size_t i = 0; i < y.size(); ++i) {
            const double t = i / sr;
            ph += 2 * kPi * tune * (55 + 50 * std::exp(-t / 0.02)) / sr;
            const double body = std::sin(ph) * std::exp(-t / (0.05 * decay)) * std::min(1.0, t / 0.002);
            const double burst = lp.run(r.noise()) * std::exp(-t / 0.004);
            y[i] = float(lvl * (0.7 * body + 0.8 * burst));
        }
    } else if (h == kSnare) {   // "K" snare: click + band noise around 2 kHz + 200 Hz body
        len(0.18);
        Biquad bp = Biquad::make(2, 2200 * tune, 0.9, sr), bp2 = Biquad::make(2, 4500 * tune, 1.2, sr);
        double ph = 0;
        for (size_t i = 0; i < y.size(); ++i) {
            const double t = i / sr;
            ph += 2 * kPi * 190 * tune / sr;
            const double nz = r.noise();
            const double noise = (bp.run(nz) + 0.5 * bp2.run(nz)) * std::exp(-t / (0.05 * decay));
            const double body = std::sin(ph) * std::exp(-t / 0.025) * std::min(1.0, t / 0.001);
            const double click = r.noise() * std::exp(-t / 0.0007);
            y[i] = float(lvl * (1.3 * noise + 0.25 * body + 0.4 * click));
        }
    } else if (h == kHat) {   // "ts": short t burst + sibilance
        len(0.09);
        Biquad h1 = Biquad::make(1, 6000 * tune, 0.7, sr), h2 = Biquad::make(1, 5000 * tune, 0.7, sr);
        for (size_t i = 0; i < y.size(); ++i) {
            const double t = i / sr;
            const double env = std::exp(-t / (0.022 * decay)) * std::min(1.0, t / 0.003);
            y[i] = float(lvl * (1.2 * h2.run(h1.run(r.noise())) * env + 0.3 * r.noise() * std::exp(-t / 0.001)));
        }
    } else {   // tongue click: sharp transient ringing at ~1.4 kHz
        len(0.05);
        const double f = 1400 * tune;
        for (size_t i = 0; i < y.size(); ++i) {
            const double t = i / sr;
            y[i] = float(lvl * (0.9 * std::sin(2 * kPi * f * t) * std::exp(-t / (0.006 * decay)) + 0.4 * r.noise() * std::exp(-t / 0.0005)));
        }
    }
    // random spectral tilt (mic distance / angle)
    const double tilt = r.range(-1, 1);
    Biquad lp = Biquad::make(0, 3000, 0.7, sr);
    for (auto& v : y) { const double l = lp.run(v); v = float(v + 0.4 * tilt * (tilt > 0 ? (v - l) : l)); }
    return y;
}

struct TrigScore { int hits = 0, correct = 0, missed = 0, doubles = 0, spurious = 0; double velByLevel[3] = {}; int nByLevel[3] = {}; };

void trainSlots(Engine& e, double sr, unsigned seed, int perSlot) {
    Rng r(seed);
    e.triggers.settings.examplesPerPass = perSlot;
    for (int s = 0; s < kNumHits; ++s) {
        e.triggers.slots[s].name = kHitNames[s];
        e.triggers.slots[s].note = kHitNotes[s];
        std::vector<float> sig(size_t(0.2 * sr), 0.0f);
        for (int k = 0; k < perSlot; ++k) {
            auto h = beatboxHit(Hit(s), r, sr, -14);
            sig.insert(sig.end(), h.begin(), h.end());
            sig.insert(sig.end(), size_t(0.3 * sr), 0.0f);
        }
        Chain c; c.noiseDb = -70;
        applyChain(sig, nullptr, c, sr, seed + unsigned(s));
        if (g_dump) {
            const std::string dir = std::string(g_dump) + "/train/" + kHitNames[s];
            std::string cmd = "mkdir -p '" + dir + "'";
            if (std::system(cmd.c_str()) == 0) voxio::writeWav(dir + "/take.wav", sig, int(sr), 16);
        }
        e.triggers.armTraining(s);
        MidiOut sink;
        for (size_t p = 0; p < sig.size(); p += 256) { sink.clear(); e.triggers.process(sig.data() + p, int(std::min<size_t>(256, sig.size() - p)), sink); }
        e.triggers.armTraining(-1);
        CHECK(e.triggers.examplesIn(s) == perSlot);
    }
    e.triggers.reset();
}

// calibrate: 0 = no, 1 = calibration hits at the normal level only, 2 = calibration hits with the performance's
// dynamics (soft / normal / loud, as the wizard asks for). Calibrated rows apply every suggestion (gain, trigger
// gate and, since round 4, trigger sensitivity).
struct TrigCase { const char* name; Chain chain; double levelSpreadDb; int calibrate; float sensitivity; double minAcc; int maxFalse; };

void runTriggerScenarios() {
    std::printf("\n== Beatbox triggers (4 sounds: kick, K-snare, ts-hat, click; 8 clean training hits each) ==\n");
    std::printf("%-26s %5s %6s %6s %6s %6s %8s  %s\n", "scenario", "hits", "corr", "acc%", "miss", "false", "lat ms", "mean vel @ -18/0/+18 dB");
    const double sr = 48000;
    Chain dry; dry.noiseDb = -70;
    Chain room; room.drrDb = 3; room.rt60 = 0.7; room.noiseDb = -62;
    Chain dirty; dirty.humDb = -40; dirty.dc = 0.1; dirty.noiseDb = -56;
    Chain clip; clip.driveDb = 14; clip.clip = 0.5; clip.noiseDb = -62;
    Chain all; all.drrDb = 6; all.rt60 = 0.6; all.humDb = -42; all.dc = 0.05; all.noiseDb = -58;
    const TrigCase cases[] = {
        {"dry",                   dry,   0,  false, 0.5f, 0.97, 1},
        {"room reverb + noise",   room,  0,  false, 0.5f, 0.90, 2},
        {"hum + DC + noise",      dirty, 0,  false, 0.5f, 0.97, 2},
        {"clipped +14 dB",        clip,  0,  false, 0.5f, 0.97, 2},
        {"level -18/0/+18 dB",    dry,   18, false, 0.5f, 0.85, 2},
        {"  same, calibrated",    dry,   18, true,  0.5f, 0.85, 2},
        {"  same, sensitivity 1", dry,   18, false, 1.0f, 0.92, 3},
        {"reverb+hum+levels",     all,   12, false, 0.5f, 0.75, 3},
        {"  same, sensitivity 0.7", all, 12, false, 0.7f, 0.78, 10},
        {"level, calibrated w/ dyn", dry,  18, 2,     0.5f, 0.92, 3},
        // Calibration in the hum-dominated room keeps sensitivity at 0.5 (soft hits too close to the noise) but its
        // gate rule (>= noise + 6 dB = -33 dB) costs soft reverberant hits: 69.8 % vs 79.2 % uncalibrated (open gap).
        {"rev+hum+lvl, cal. w/ dyn", all,  12, 2,     0.5f, 0.66, 3},
    };
    Engine e;
    e.triggersOn = true;
    e.pitchOn = false;
    e.prepare(sr, 512);
    trainSlots(e, sr, 4242, 8);
    unsigned seed = 300;
    int totHits = 0, totCorrect = 0, totFalse = 0;
    for (const auto& c : cases) {
        ++seed;
        Rng r(seed);
        std::vector<float> x(size_t(0.3 * sr), 0.0f);
        std::vector<int64_t> start;
        std::vector<int> kind, lvlClass;
        const int hits = 96;
        for (int h = 0; h < hits; ++h) {
            const int k = r.irange(0, kNumHits - 1);
            int lc = 1;
            double lvl = -14;
            if (c.levelSpreadDb > 0) { lc = h % 3; lvl += (lc - 1) * c.levelSpreadDb; }
            auto hit = beatboxHit(Hit(k), r, sr, lvl);
            const size_t gap = size_t(r.range(0.16, 0.40) * sr);
            start.push_back(int64_t(x.size()));
            kind.push_back(k);
            lvlClass.push_back(lc);
            std::vector<float> seg(gap, 0.0f);
            for (size_t i = 0; i < std::min(gap, hit.size()); ++i) seg[i] = hit[i];
            x.insert(x.end(), seg.begin(), seg.end());
        }
        x.insert(x.end(), size_t(0.5 * sr), 0.0f);
        applyChain(x, nullptr, c.chain, sr, seed);
        dumpWav(std::string("beatbox_") + std::to_string(seed), x, sr);
        e.inputGainDb = 0;
        e.triggers.settings.gateDb = TriggerSettings{}.gateDb;
        e.triggers.settings.sensitivity = c.sensitivity;
        if (c.calibrate) {
            // Calibration wizard as the user would run it: 2 s of room, then hits at normal performance level.
            std::vector<float> cal(size_t(2.2 * sr), 0.0f);
            Rng cr(seed + 1000);
            int ci = 0;
            while (cal.size() < size_t(7.0 * sr)) {
                // dynamics take: soft / normal / loud, the loud hits 6 dB below the performance's accents (no clipping)
                const int cls = ci++ % 3;
                const double lvl = c.calibrate == 2 ? -14 + (cls == 0 ? -c.levelSpreadDb : cls == 2 ? c.levelSpreadDb - 6 : 0.0) : -14;
                auto h = beatboxHit(Hit(cr.irange(0, kNumHits - 1)), cr, sr, lvl);
                cal.insert(cal.end(), h.begin(), h.end());
                cal.insert(cal.end(), size_t(cr.range(0.1, 0.25) * sr), 0.0f);
            }
            applyChain(cal, nullptr, c.chain, sr, seed + 2000);
            Calibrator calib(sr);
            calib.begin();
            for (size_t p = 0; p < cal.size(); p += 256) calib.process(cal.data() + p, int(std::min<size_t>(256, cal.size() - p)));
            const CalibrationResult cres = calib.result();
            CHECK(calib.phase() == CalPhase::Done);
            CHECK(cres.ok || c.chain.humDb > -100);   // the reverb + hum room is reported as too noisy (suggestions still apply)
            {
                e.inputGainDb = cres.suggestedInputGainDb;
                e.triggers.settings.gateDb = cres.suggestedTriggerGateDb;
                e.triggers.settings.sensitivity = cres.suggestedTriggerSensitivity;
            }
            std::printf("   calibration (%s): gain %+.1f dB, trigger gate %.1f dB (noise %.1f dB), %d events, dynamic range %.1f dB -> "
                        "sensitivity %.2f\n", cres.ok ? "ok" : "not ok", double(cres.suggestedInputGainDb), double(cres.suggestedTriggerGateDb), double(cres.noiseFloorDb),
                        cres.eventCount, double(cres.voiceDynamicRangeDb), double(cres.suggestedTriggerSensitivity));
        }
        e.reset();
        auto evs = runEngine(e, x, seed);
        TrigScore sc;
        sc.hits = hits;
        std::vector<int> count(start.size(), 0);
        double lat = 0;
        int latN = 0;
        for (const auto& a : evs) {
            if (!isOn(a.e)) continue;
            int best = -1;
            for (size_t h = 0; h < start.size(); ++h)
                if (a.t >= start[h] && a.t - start[h] <= int64_t(0.045 * sr)) best = int(h);
            if (best < 0) { ++sc.spurious; continue; }
            if (++count[size_t(best)] > 1) { ++sc.doubles; continue; }
            lat += double(a.t - start[size_t(best)]) * 1000.0 / sr; ++latN;
            if (a.e.data1 == kHitNotes[kind[size_t(best)]]) ++sc.correct;
            sc.velByLevel[lvlClass[size_t(best)]] += a.e.data2;
            ++sc.nByLevel[lvlClass[size_t(best)]];
        }
        int missByLevel[3] = {};
        for (size_t h = 0; h < count.size(); ++h) if (!count[h]) { ++sc.missed; ++missByLevel[lvlClass[h]]; }
        if (std::getenv("VOXCUE_REALISM_VERBOSE"))
            std::printf("   misses by level class (-/0/+): %d %d %d\n", missByLevel[0], missByLevel[1], missByLevel[2]);
        const int falseTrig = sc.doubles + sc.spurious;
        char vel[64];
        if (c.levelSpreadDb > 0)
            std::snprintf(vel, sizeof vel, "%.0f / %.0f / %.0f", sc.nByLevel[0] ? sc.velByLevel[0] / sc.nByLevel[0] : 0.0,
                          sc.nByLevel[1] ? sc.velByLevel[1] / sc.nByLevel[1] : 0.0, sc.nByLevel[2] ? sc.velByLevel[2] / sc.nByLevel[2] : 0.0);
        else std::snprintf(vel, sizeof vel, "-");
        std::printf("%-26s %5d %6d %6.1f %6d %6d %8.1f  %s\n", c.name, hits, sc.correct, 100.0 * sc.correct / hits, sc.missed, falseTrig,
                    latN ? lat / latN : 0.0, vel);
        CHECK(double(sc.correct) / hits >= c.minAcc);
        CHECK(falseTrig <= c.maxFalse);
        if (c.levelSpreadDb > 0 && sc.nByLevel[0] && sc.nByLevel[2])
            CHECK(sc.velByLevel[2] / sc.nByLevel[2] > sc.velByLevel[0] / sc.nByLevel[0] + 20);   // velocity follows level
        totHits += hits; totCorrect += sc.correct; totFalse += falseTrig;
    }
    e.inputGainDb = 0;
    e.triggers.settings.gateDb = TriggerSettings{}.gateDb;
    e.triggers.settings.sensitivity = 0.5f;
    std::printf("%-26s %5d %6d %6.1f %6s %6d\n", "TOTAL", totHits, totCorrect, 100.0 * totCorrect / totHits, "", totFalse);

    // False triggers on background only and while singing (triggers + pitch together).
    {
        std::vector<float> x(size_t(8 * sr), 0.0f);
        Chain c; c.humDb = -36; c.dc = 0.1; c.noiseDb = -54; c.drrDb = 0;
        applyChain(x, nullptr, c, sr, 99);
        e.reset();
        int ons = 0;
        for (const auto& a : runEngine(e, x, 3)) {
            ons += isOn(a.e);
            if (isOn(a.e) && std::getenv("VOXCUE_REALISM_VERBOSE")) std::printf("   false trigger at %.3f s note %d\n", double(a.t) / sr, a.e.data1);
        }
        std::printf("%-26s false triggers: %d\n", "8 s hum+DC+noise", ons);
        CHECK(ons == 0);

        Rng r(55);
        Singer sg;
        auto mel = makeMelody(r, 45, 57, 16, 0.3);
        Phrase p = singPhrase(sr, sg, mel, 55);
        // Sung syllables with consonants ("t", "d", "s") and vowel onsets are onsets too. TriggerSettings::ignoreSung
        // (default on) ignores onsets while a stable sung tone was heard within 300 ms unless they are a clear
        // percussive transient. Round 3 (no ignoreSung): 18 triggers.
        int trigOn = 0, trigOff = 0, suppressed = 0;
        for (int pass = 0; pass < 2; ++pass) {
            e.triggers.settings.ignoreSung = pass == 0;
            e.reset();
            e.pitchOn = true;
            int trig = 0;
            for (const auto& a : runEngine(e, p.x, 4)) trig += isOn(a.e) && (a.e.status & 0x0F) == 9;
            if (pass == 0) { trigOn = trig; suppressed = e.triggers.sungSuppressed(); } else trigOff = trig;
            e.pitchOn = false;
        }
        e.triggers.settings.ignoreSung = true;
        std::printf("%-26s triggers fired on 16 sung notes: %d with ignoreSung (%d onsets ignored), %d without (minMatch %.2f)\n",
                    "singing, triggers on", trigOn, suppressed, trigOff, double(e.triggers.settings.minMatch));
        CHECK(trigOn <= 3);
        CHECK(trigOff >= trigOn);

        // Same take, pitch off: ignoreSung uses the trigger engine's internal pitch tracker.
        e.reset();
        int trigNoPitch = 0;
        for (const auto& a : runEngine(e, p.x, 4)) trigNoPitch += isOn(a.e) && (a.e.status & 0x0F) == 9;
        std::printf("%-26s triggers fired on 16 sung notes: %d (pitch off, internal tracker)\n", "singing, triggers only", trigNoPitch);
        CHECK(trigNoPitch <= 3);

        // Hits after singing: 12 sung notes, each followed by one beatbox hit `gap` after the note ends (normal level
        // -14 dB and accented +12 dB). Shows the cost of the 300 ms sung-context hold.
        std::printf("%-26s %6s %8s %8s %8s\n", "hits after a sung note", "gap ms", "level", "ignore", "no-ign.");
        for (double gap : {0.15, 0.45}) {
            for (double lvl : {-14.0, -2.0}) {
                Rng hr(int(gap * 1000) + int(lvl) + 900);
                Singer hs;
                std::vector<float> x(size_t(0.3 * sr), 0.0f);
                std::vector<int64_t> hitAt;
                std::vector<int> hitKind;
                for (int k = 0; k < 12; ++k) {
                    std::vector<NoteSpec> one = {{hr.irange(45, 57), hr.range(0.3, 0.5), false, 'a', 0, 0.0}};
                    one[0].midi = inScale(one[0].midi, 0, Scale::Major) ? one[0].midi : one[0].midi + 1;
                    Phrase ph = singPhrase(sr, hs, one, unsigned(950 + k));
                    const size_t end = size_t(ph.ref[0].off * sr);
                    x.insert(x.end(), ph.x.begin(), ph.x.begin() + long(std::min(end, ph.x.size())));
                    x.insert(x.end(), size_t(gap * sr), 0.0f);
                    const int kind = hr.irange(0, kNumHits - 1);
                    auto h = beatboxHit(Hit(kind), hr, sr, lvl);
                    hitAt.push_back(int64_t(x.size()));
                    hitKind.push_back(kind);
                    x.insert(x.end(), h.begin(), h.end());
                    x.insert(x.end(), size_t(0.25 * sr), 0.0f);
                }
                Chain hc; hc.noiseDb = -70;
                applyChain(x, nullptr, hc, sr, 31);
                int correct[2] = {};
                for (int pass = 0; pass < 2; ++pass) {
                    e.triggers.settings.ignoreSung = pass == 0;
                    e.reset();
                    e.pitchOn = true;
                    for (const auto& a : runEngine(e, x, 6)) {
                        if (!isOn(a.e) || (a.e.status & 0x0F) != 9) continue;
                        for (size_t h = 0; h < hitAt.size(); ++h)
                            if (a.t >= hitAt[h] && a.t - hitAt[h] <= int64_t(0.045 * sr) && a.e.data1 == kHitNotes[hitKind[h]]) ++correct[pass];
                    }
                    e.pitchOn = false;
                }
                e.triggers.settings.ignoreSung = true;
                char l[16];
                std::snprintf(l, sizeof l, "%+.0f dB", lvl);
                std::printf("%-26s %6.0f %8s %5d/12 %5d/12\n", "", gap * 1000, l, correct[0], correct[1]);
                if (gap > 0.4) CHECK(correct[0] >= correct[1] - 1);   // outside the hold, ignoreSung costs nothing
            }
        }
    }
}

// ------------------------------------------------------------------------------------------------ vowels
void runVowelScenarios() {
    std::printf("\n== Vowel dials (share of voiced blocks where the target dial dominates; mean likeness) ==\n");
    std::printf("%-30s %7s %6s %6s %6s %6s\n", "scenario", "target", "domin", "A", "E", "O");
    struct VCase { char vowel; char expect; bool female; double midi; bool room; double minDom; };
    // expect: 'a' -> A dial, 'e' -> E, 'o' -> O; 'i' folds into E, 'u' folds into O (documented in Expression.cpp).
    const VCase cases[] = {
        {'a', 'a', false, 48, false, 0.80}, {'e', 'e', false, 48, false, 0.80}, {'o', 'o', false, 48, false, 0.80},
        {'i', 'e', false, 48, false, 0.60}, {'u', 'o', false, 48, false, 0.60},
        {'a', 'a', true, 60, false, 0.70}, {'e', 'e', true, 60, false, 0.70}, {'o', 'o', true, 60, false, 0.70},
        {'i', 'e', true, 60, false, 0.50}, {'u', 'o', true, 60, false, 0.50},
        {'a', 'a', false, 50, true, 0.70}, {'e', 'e', false, 50, true, 0.70}, {'o', 'o', false, 50, true, 0.70},
        {'a', 'a', true, 64, true, 0.60}, {'e', 'e', true, 64, true, 0.60}, {'o', 'o', true, 64, true, 0.60},
    };
    unsigned seed = 500;
    int pass = 0;
    for (const auto& c : cases) {
        ++seed;
        const double sr = 48000;
        Singer sg;
        sg.female = c.female;
        sg.oq = c.female ? 0.7 : 0.6;
        sg.breath = c.female ? 0.08 : 0.05;
        sg.vibCents = 40;
        VoiceSynth v(sr, sg, seed);
        v.rest(0.2);
        v.curMidi = c.midi - 0.5;
        v.F[0] = vowelFormants(c.vowel, c.female).f[0];
        v.seg(1.6, c.midi, 0.08, 1.0, 0.04, 0.06, vowelFormants(c.vowel, c.female), 1, 0, 0, 0, 0);
        v.rest(0.3);
        double pk = 0;
        for (float s : v.out) pk = std::max(pk, double(std::fabs(s)));
        for (auto& s : v.out) s = float(s * 0.3 / pk);
        Chain ch; ch.noiseDb = -66;
        if (c.room) { ch.drrDb = 3; ch.rt60 = 0.7; ch.humDb = -46; ch.noiseDb = -60; }
        applyChain(v.out, nullptr, ch, sr, seed);
        Engine e;
        e.pitchOn = false;
        e.expressionOn = true;
        e.prepare(sr, 256);
        MidiOut out;
        int voiced = 0, dom = 0;
        double sa = 0, se = 0, so = 0;
        const size_t from = size_t(0.45 * sr), to = size_t(1.7 * sr);
        for (size_t p = 0; p + 256 <= v.out.size(); p += 256) {
            out.clear();
            e.process(v.out.data() + p, 256, out);
            if (p < from || p > to) continue;
            const VowelState st = e.expression.state();
            if (!st.voiced) continue;
            ++voiced;
            sa += st.a; se += st.e; so += st.o;
            const float tgt = c.expect == 'a' ? st.a : c.expect == 'e' ? st.e : st.o;
            if (tgt >= st.a && tgt >= st.e && tgt >= st.o && tgt > 0.1f) ++dom;
        }
        const double frac = voiced ? double(dom) / voiced : 0.0;
        char name[64];
        std::snprintf(name, sizeof name, "%s /%c/ %.0f Hz%s", c.female ? "female" : "male", c.vowel, double(midiToHz(float(c.midi))),
                      c.room ? " room+hum" : "");
        std::printf("%-30s %7c %6.2f %6.2f %6.2f %6.2f\n", name, char(std::toupper(c.expect)), frac, voiced ? sa / voiced : 0.0,
                    voiced ? se / voiced : 0.0, voiced ? so / voiced : 0.0);
        CHECK(voiced > 100);
        CHECK(frac >= c.minDom);
        pass += frac >= c.minDom;
    }
    std::printf("vowel cases passing: %d / %zu\n", pass, sizeof cases / sizeof cases[0]);
    // ENV dial must not be held up by a DC offset (cheap interface) on an otherwise quiet input.
    {
        const double sr = 48000;
        std::vector<float> x(size_t(2 * sr), 0.0f);
        Chain c; c.dc = 0.1; c.noiseDb = -66; c.humDb = -60;
        applyChain(x, nullptr, c, sr, 9);
        Engine e;
        e.pitchOn = false;
        e.expressionOn = true;
        e.prepare(sr, 256);
        MidiOut out;
        for (size_t p = 0; p + 256 <= x.size(); p += 256) { out.clear(); e.process(x.data() + p, 256, out); }
        const float lvl = e.expression.state().level;
        std::printf("ENV dial on DC 0.1 + noise -66 + hum -60 dB: level %.3f\n", double(lvl));
        CHECK(lvl < 0.15f);
    }
}

} // namespace

int main() {
    g_dump = std::getenv("VOXCUE_REALISM_DUMP");
    runPitchScenarios();
    runTriggerScenarios();
    runVowelScenarios();
    TEST_MAIN_END();
}
