// Streaming YIN pitch detector.
//
// Layout: an analysis window of W = N + tauMax samples (N = integration length = tauMax, so the
// window holds >= 2 periods of minHz). Every hop of H samples the difference function
//     d(tau) = sum_{j=0}^{N-1} (x[j] - x[j+tau])^2,   tau = 0..tauMax
// is updated incrementally (subtract the H terms that left the window, add the H new ones), which
// costs 2*H*tauMax per hop instead of N*tauMax. A full recompute every kFullEvery hops bounds
// floating-point drift. All buffers are allocated in prepare() for the largest window any range can use
// (kMaxInstrumentWindow), so setRange()/setVoiceRange() only re-index and clear them: they never allocate and may be
// called on the audio thread between process() calls. process() never allocates (apart from appending to `out`).
//
// Voice range presets (F51 / F47): the window is W = 2 * tauMax, tauMax = ceil(sr / minHz) + 1, so the analysis
// latency is ~2 / minHz. Presets (minHz..maxHz, window at 48 kHz):
//   Full        60..1200 Hz   33.4 ms   (default; same as before)
//   Bass        65..420  Hz   30.8 ms   (E2 82 Hz with a scoop margin)
//   Baritone    80..520  Hz   25.0 ms   (G2 98 Hz)
//   Tenor      100..700  Hz   20.0 ms   (C3 131 Hz)
//   Alto       120..1000 Hz   16.7 ms   (E3 165 Hz)
//   Soprano    150..1300 Hz   13.4 ms   (A3 220 Hz chest notes)
//   Instrument  40..2000 Hz   50.1 ms   (bass guitar low E 41 Hz .. high lead lines; window cap 4096)
// The voice presets keep the 2048-sample cap of the Full range (at 96 kHz Full is therefore limited to ~94 Hz, as
// before); only Instrument may use up to 4096.
#include "vox/PitchTracker.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace vox {

namespace {
constexpr int kMaxWindow = 2048;   // cap on W (setRange and the voice presets)
constexpr int kMaxInstrumentWindow = 4096;   // cap on W for VoiceRange::Instrument
constexpr int kFullEvery = 64;     // full recompute period (hops)
constexpr float kSubMultipleTol = 0.1f;   // see the sub-multiple guard in analyse()
}

struct PitchTracker::Impl {
    double sr = 0.0;
    float minHz = 60.0f, maxHz = 1200.0f, thresh = 0.15f;
    int capW = kMaxWindow;
    VoiceRange range = VoiceRange::Full;

    int H = 128, tauMin = 2, tauMax = 800, N = 800, W = 1600;

    std::vector<float> buf;     // W + H: [0,W) current window, [W, W+H) incoming hop
    std::vector<double> d;      // difference function, tauMax+1
    std::vector<float> delta;   // per-hop increment, tauMax+1
    std::vector<float> cmnd;    // cumulative mean normalised difference, tauMax+1
    int fill = 0;               // samples pending in the hop area
    int hopsSinceFull = 0;
    bool needFull = true;
    double lastMs = 0.0;        // mean square of the previous analysis window
    double msAtFull = 0.0;      // mean square of the window at the last exact computation

    int hopFor() const { return int(std::lround(sr / 375.0)); }   // 128 @ 48k, 118 @ 44.1k

    // Allocates every buffer for the largest window (called from prepare() only).
    void allocate() {
        const int maxTau = kMaxInstrumentWindow / 2;
        buf.assign(size_t(kMaxInstrumentWindow + std::max(32, hopFor())), 0.0f);
        d.assign(size_t(maxTau + 1), 0.0);
        delta.assign(size_t(maxTau + 1), 0.0f);
        cmnd.assign(size_t(maxTau + 1), 1.0f);
    }

    // Window geometry for minHz/maxHz; no allocation once allocate() ran.
    void configure() {
        if (sr <= 0 || buf.empty()) return;
        const float lo = std::max(10.0f, std::min(minHz, maxHz * 0.5f));
        const float hi = std::max(lo * 2.0f, maxHz);
        tauMax = std::min(int(std::ceil(sr / lo)) + 1, capW / 2);
        N = tauMax;
        W = N + tauMax;
        tauMin = std::max(2, int(std::floor(sr / hi)));
        if (tauMin > tauMax - 3) tauMin = std::max(2, tauMax - 3);
        H = std::clamp(hopFor(), 32, N);
        clear();
    }

    void clear() {
        std::fill(buf.begin(), buf.end(), 0.0f);
        std::fill(d.begin(), d.end(), 0.0);
        fill = 0;
        hopsSinceFull = 0;
        needFull = true;
        lastMs = msAtFull = 0.0;
    }

    void fullDifference() {
        const float* x = buf.data();
        for (int tau = 0; tau <= tauMax; ++tau) {
            const float* y = x + tau;
            float a0 = 0, a1 = 0, a2 = 0, a3 = 0;
            int j = 0;
            for (; j + 3 < N; j += 4) {
                const float t0 = x[j] - y[j], t1 = x[j + 1] - y[j + 1];
                const float t2 = x[j + 2] - y[j + 2], t3 = x[j + 3] - y[j + 3];
                a0 += t0 * t0; a1 += t1 * t1; a2 += t2 * t2; a3 += t3 * t3;
            }
            for (; j < N; ++j) { const float t = x[j] - y[j]; a0 += t * t; }
            d[size_t(tau)] = double(a0) + double(a1) + double(a2) + double(a3);
        }
    }

    // Called with the old window in buf[0,W) and the new hop in buf[W, W+H).
    void incrementalDifference() {
        const float* __restrict x = buf.data();
        float* __restrict dl = delta.data();
        const int T = tauMax + 1;
        const int T8 = T & ~7;
        std::fill(dl, dl + T, 0.0f);
        for (int k = 0; k < H; ++k) {
            const float a = x[k];
            const float* __restrict xa = x + k;
            const float b = x[N + k];
            const float* __restrict xb = x + N + k;
            // Explicit 8-wide blocks so the basic-block (SLP) vectoriser handles it even at -O2.
            for (int tau = 0; tau < T8; tau += 8) {
                float r[8];
                for (int u = 0; u < 8; ++u) {
                    const float ta = a - xa[tau + u];
                    const float tb = b - xb[tau + u];
                    r[u] = tb * tb - ta * ta;
                }
                for (int u = 0; u < 8; ++u) dl[tau + u] += r[u];
            }
            for (int tau = T8; tau < T; ++tau) {
                const float ta = a - xa[tau];
                const float tb = b - xb[tau];
                dl[tau] += tb * tb - ta * ta;
            }
        }
        for (int tau = 0; tau < T; ++tau) d[size_t(tau)] += double(dl[tau]);
    }

    void analyse(int offset, std::vector<Estimate>& out) {
        // Level jumps make the rounding residue of the incremental update large compared with the
        // true difference values (a loud note's residue vs. a quiet onset or noise floor), which
        // can fake a confident pitch. Recompute exactly on a sharp rise (new hop >> window level)
        // or after a 20 dB fall since the last exact computation.
        double hopSs = 0;
        for (int i = 0; i < H; ++i) { const double v = buf[size_t(W + i)]; hopSs += v * v; }
        const double hopMs = hopSs / H;
        if (hopMs > 4.0 * lastMs + 1e-10 || lastMs < 0.01 * msAtFull) needFull = true;

        const bool full = needFull || hopsSinceFull >= kFullEvery;
        if (!full) incrementalDifference();
        std::memmove(buf.data(), buf.data() + H, sizeof(float) * size_t(W));
        if (full) {
            fullDifference();
            needFull = false;
            hopsSinceFull = 0;
        } else {
            ++hopsSinceFull;
        }

        Estimate e;
        e.sampleOffset = offset;

        double ss = 0;
        for (int i = 0; i < W; ++i) ss += double(buf[size_t(i)]) * buf[size_t(i)];
        const double ms = ss / W;
        e.rmsDb = ms > 1e-12 ? float(10.0 * std::log10(ms)) : -120.0f;
        if (ms < 1e-10) {
            // (Near-)silent window: the true difference function is ~0 everywhere; reset it exactly.
            std::fill(d.begin(), d.end(), 0.0);
            hopsSinceFull = 0;
            msAtFull = ms;
        } else if (full) {
            msAtFull = ms;
        }
        lastMs = ms;

        // Cumulative mean normalised difference.
        cmnd[0] = 1.0f;
        double run = 0;
        const double energyFloor = 1e-9 * double(N);
        for (int tau = 1; tau <= tauMax; ++tau) {
            const double dt = std::max(0.0, d[size_t(tau)]);
            run += dt;
            cmnd[size_t(tau)] = run > energyFloor ? float(dt * tau / run) : 1.0f;
        }

        // Absolute threshold: first dip below thresh, then descend to its local minimum.
        const int hiTau = tauMax - 1;
        int best = -1;
        for (int tau = tauMin; tau <= hiTau; ++tau) {
            if (cmnd[size_t(tau)] < thresh) {
                while (tau + 1 <= hiTau && cmnd[size_t(tau + 1)] < cmnd[size_t(tau)]) ++tau;
                best = tau;
                break;
            }
        }
        if (best < 0) {   // no dip: global minimum
            best = tauMin;
            for (int tau = tauMin + 1; tau <= hiTau; ++tau)
                if (cmnd[size_t(tau)] < cmnd[size_t(best)]) best = tau;
            // Sub-multiple guard (round 4): while the window is only partly filled (onsets, especially with the long
            // Instrument window) the normalised difference keeps falling with tau, so the global minimum can sit
            // at 2x or 3x the true period. Prefer best/k (k = 3, 2) when it has a local minimum nearly as deep.
            for (int k = 3; k >= 2; --k) {
                const int c0 = best / k;
                if (c0 - 2 < tauMin) continue;
                int b = c0 - 2;
                for (int tau = c0 - 1; tau <= c0 + 2; ++tau) if (cmnd[size_t(tau)] < cmnd[size_t(b)]) b = tau;
                if (cmnd[size_t(b)] <= cmnd[size_t(best)] + kSubMultipleTol) { best = b; break; }
            }
        } else {
            // Cheap octave guard: if the dip at ~2*tau is much deeper, the true period is 2*tau.
            const int t2 = best * 2;
            if (t2 + 2 <= hiTau && cmnd[size_t(best)] > 0.05f) {
                int b2 = t2 - 2;
                for (int tau = t2 - 1; tau <= t2 + 2; ++tau)
                    if (cmnd[size_t(tau)] < cmnd[size_t(b2)]) b2 = tau;
                if (cmnd[size_t(b2)] < 0.4f * cmnd[size_t(best)]) best = b2;
            }
        }

        const float c = cmnd[size_t(best)];
        e.confidence = std::clamp(1.0f - c, 0.0f, 1.0f);

        if (e.rmsDb > -90.0f && c < 0.5f) {
            // Parabolic interpolation on the raw difference function.
            double shift = 0;
            if (best > 1 && best < tauMax) {
                const double a = d[size_t(best - 1)], b = d[size_t(best)], cc = d[size_t(best + 1)];
                const double den = a - 2 * b + cc;
                if (den > 0) shift = std::clamp(0.5 * (a - cc) / den, -1.0, 1.0);
            }
            e.hz = float(sr / (double(best) + shift));
        } else {
            e.hz = 0.0f;
            if (e.rmsDb <= -90.0f) e.confidence = 0.0f;
        }
        out.push_back(e);
    }
};

PitchTracker::PitchTracker() : impl(new Impl) {}
PitchTracker::~PitchTracker() { delete impl; }

void PitchTracker::prepare(double sampleRate, int /*maxBlockSize*/) {
    impl->sr = sampleRate > 0 ? sampleRate : 48000.0;
    impl->allocate();
    impl->configure();
}

void PitchTracker::reset() { impl->clear(); }

void PitchTracker::setRange(float minHz, float maxHz) {
    if (!(minHz > 0) || !(maxHz > minHz)) return;
    if (minHz == impl->minHz && maxHz == impl->maxHz && impl->capW == kMaxWindow) return;
    impl->minHz = minHz;
    impl->maxHz = maxHz;
    impl->capW = kMaxWindow;
    impl->range = VoiceRange::Full;
    if (minHz != 60.0f || maxHz != 1200.0f) impl->range = VoiceRange(-1);   // custom
    impl->configure();   // no allocation; resets the analysis state (call between process() calls)
}

void voiceRangeHz(VoiceRange r, float& minHz, float& maxHz) {
    switch (r) {
        case VoiceRange::Bass:       minHz = 65.0f;  maxHz = 420.0f;  break;
        case VoiceRange::Baritone:   minHz = 80.0f;  maxHz = 520.0f;  break;
        case VoiceRange::Tenor:      minHz = 100.0f; maxHz = 700.0f;  break;
        case VoiceRange::Alto:       minHz = 120.0f; maxHz = 1000.0f; break;
        case VoiceRange::Soprano:    minHz = 150.0f; maxHz = 1300.0f; break;
        case VoiceRange::Instrument: minHz = 40.0f;  maxHz = 2000.0f; break;
        case VoiceRange::Full: default: minHz = 60.0f; maxHz = 1200.0f; break;
    }
}

const char* voiceRangeName(VoiceRange r) {
    switch (r) {
        case VoiceRange::Full: return "Full";
        case VoiceRange::Bass: return "Bass";
        case VoiceRange::Baritone: return "Baritone";
        case VoiceRange::Tenor: return "Tenor";
        case VoiceRange::Alto: return "Alto";
        case VoiceRange::Soprano: return "Soprano";
        case VoiceRange::Instrument: return "Instrument";
    }
    return "Custom";
}

void PitchTracker::setVoiceRange(VoiceRange r) {
    if (int(r) < 0 || int(r) >= kNumVoiceRanges) r = VoiceRange::Full;
    float lo, hi;
    voiceRangeHz(r, lo, hi);
    const int cap = r == VoiceRange::Instrument ? kMaxInstrumentWindow : kMaxWindow;
    if (r == impl->range && lo == impl->minHz && hi == impl->maxHz && cap == impl->capW) return;
    impl->minHz = lo;
    impl->maxHz = hi;
    impl->capW = cap;
    impl->range = r;
    impl->configure();   // no allocation; resets the analysis state
}

VoiceRange PitchTracker::voiceRange() const {
    return int(impl->range) < 0 ? VoiceRange::Full : impl->range;
}

void PitchTracker::setThreshold(float t) { impl->thresh = std::clamp(t, 0.01f, 0.9f); }

int PitchTracker::latencySamples() const { return impl->W; }

int PitchTracker::latencySamplesFor(VoiceRange r, double sampleRate) {
    if (!(sampleRate > 0)) sampleRate = 48000.0;
    float lo, hi;
    voiceRangeHz(r, lo, hi);
    const int cap = r == VoiceRange::Instrument ? kMaxInstrumentWindow : kMaxWindow;
    const float l = std::max(10.0f, std::min(lo, hi * 0.5f));
    return 2 * std::min(int(std::ceil(sampleRate / l)) + 1, cap / 2);
}

void PitchTracker::process(const float* x, int n, std::vector<Estimate>& out) {
    Impl& m = *impl;
    if (m.sr <= 0) prepare(48000.0, n);
    int i = 0;
    while (i < n) {
        const int take = std::min(m.H - m.fill, n - i);
        float* dst = m.buf.data() + m.W + m.fill;
        for (int k = 0; k < take; ++k) {
            const float v = x[i + k];
            dst[k] = std::isfinite(v) ? v : 0.0f;
        }
        m.fill += take;
        i += take;
        if (m.fill == m.H) {
            m.analyse(i - 1, out);
            m.fill = 0;
        }
    }
}

} // namespace vox
