// VoxCue expression engine: level envelope + LPC formant vowel detector -> MIDI CC.
//
// Signal flow (all per-sample state, so output is independent of host block size):
//   x ──► |x| peak (15 ms) ──► dB ──► floor..ceil → 0..1 ──► attack/release one-pole ──► level
//   x ──► 6th-order Butterworth anti-alias ──► decimate by D (fs' ≈ 11–12 kHz) ──► ring buffer
//         every ~10 ms: 30 ms frame → voicing (energy, normalised autocorrelation, ZCR)
//                                 → pre-emphasis, Hann, autocorrelation + lag window
//                                 → Levinson-Durbin LPC → Aberth-Ehrlich polynomial roots
//                                 → plausible F1/F2 → soft vowel likeness (Gaussian, log-freq)
//   level, a, e, o ──► smoothing one-pole ──► outMin..outMax (per dial) with hysteresis ──► per-CC rate limit ──► out
//   MAP / MIDI learn: requestLearn(d) → for 1 s only dial d's CC is sent as a 0→127→0 sweep (rate-limited like
//   normal output, final value 0 always sent); then normal output resumes and all enabled dials re-send.
//
// Real-time safety: every buffer is allocated in prepare(); process() only appends to `out`.
#include "vox/Expression.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <complex>
#include <vector>

namespace vox {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr int kMaxOrder = 18;
constexpr int kMaxCand = kMaxOrder;

using cplx = std::complex<double>;

// Transposed direct form II biquad (double precision).
struct Biquad {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void lowpass(double fs, double fc, double q) {
        const double w = 2 * kPi * fc / fs, cw = std::cos(w), al = std::sin(w) / (2 * q);
        const double a0 = 1 + al;
        b0 = (1 - cw) * 0.5 / a0; b1 = (1 - cw) / a0; b2 = b0;
        a1 = -2 * cw / a0; a2 = (1 - al) / a0;
    }
    void clear() { z1 = z2 = 0; }
    double run(double x) {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
};

inline double onePoleCoef(double ms, double fs) {
    if (ms <= 0.0) return 1.0;
    return 1.0 - std::exp(-1000.0 / (ms * fs));
}
inline double clamp01(double v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }

// Vowel targets in Hz (F1, F2).
struct Target { double f1, f2; };
constexpr Target kA  {740.0, 1220.0};
constexpr Target kE  {470.0, 2000.0};   // "eh"
constexpr Target kEE {290.0, 2300.0};   // "ee", folded into E
constexpr Target kO  {500.0,  850.0};   // "oh"
constexpr Target kOO {310.0,  800.0};   // "oo", folded into O
constexpr double kSigmaF1 = 0.45;       // octaves
constexpr double kSigmaF2 = 0.33;       // octaves
constexpr double kNullDist = 2.2;       // "none of the above" competitor (in sigmas)

inline double gauss(double f1, double f2, const Target& t) {
    const double d1 = std::log2(f1 / t.f1) / kSigmaF1;
    const double d2 = std::log2(f2 / t.f2) / kSigmaF2;
    return std::exp(-0.5 * (d1 * d1 + d2 * d2));
}

} // namespace

struct ExpressionEngine::Impl {
    // ---- configuration derived in prepare()
    double sr = 44100.0;
    int D = 4;              // decimation factor
    double fsd = 11025.0;   // analysis rate
    bool useAA = true;
    Biquad aa[3];
    int frameLen = 331, hop = 110, order = 12;
    double preEmph = 0.97;
    int lagMin = 18, lagMax = 184;   // periodicity search range (600..60 Hz)

    // ---- buffers (preallocated)
    std::vector<double> ring, frame, pre, win, lagWin, energyPrefix;
    int ringPos = 0, filled = 0, hopCount = 0, decimPhase = 0;

    // ---- envelope
    double peak = 0.0, lvl = 0.0;
    double dcR = 0.9987, dcX1 = 0.0, dcY1 = 0.0;
    bool dcInit = false;

    // ---- vowel targets & smoothers
    double tA = 0, tE = 0, tO = 0;
    double sEnv = 0, sA = 0, sE = 0, sO = 0;
    int invalidFrames = 0;

    // ---- CC output state: 0 = env, 1 = A, 2 = E, 3 = O
    int lastSent[4] = {-1, -1, -1, -1};
    int lastNum[4] = {-1, -1, -1, -1};
    int lastChan = -1;
    int since[4] = {0, 0, 0, 0};

    // ---- MIDI-learn sweep
    std::atomic<int> learnReq{-1};
    std::atomic<int> learnDial{-1};
    long learnPos = 0, learnLen = 0;
    int learnLast = -1;

    // ---- UI-visible state
    std::atomic<float> uiA{0}, uiE{0}, uiO{0}, uiF1{0}, uiF2{0}, uiLevel{0};
    std::atomic<bool> uiVoiced{false};

    void prepare(double fs) {
        sr = fs > 0 ? fs : 44100.0;
        D = std::max(1, int(std::floor(sr / 11000.0)));
        fsd = sr / D;
        useAA = D > 1;
        if (useAA) {
            const double fc = 0.42 * fsd;
            const double qs[3] = {0.51763809, 0.70710678, 1.93185165};   // 6th-order Butterworth
            for (int k = 0; k < 3; ++k) aa[k].lowpass(sr, fc, qs[k]);
        }
        frameLen = std::max(64, int(std::lround(0.030 * fsd)));
        hop = std::max(16, int(std::lround(0.010 * fsd)));
        order = std::clamp(int(fsd / 1000.0) + 1, 10, kMaxOrder);
        preEmph = std::exp(-2.0 * kPi * 50.0 / fsd);
        lagMin = std::max(2, int(fsd / 600.0));
        lagMax = std::min(frameLen - frameLen / 3, int(fsd / 60.0));

        ring.assign(size_t(frameLen), 0.0);
        frame.assign(size_t(frameLen), 0.0);
        pre.assign(size_t(frameLen), 0.0);
        energyPrefix.assign(size_t(frameLen + 1), 0.0);
        win.resize(size_t(frameLen));
        for (int i = 0; i < frameLen; ++i) win[size_t(i)] = 0.5 - 0.5 * std::cos(2 * kPi * (i + 0.5) / frameLen);
        // Gaussian lag window (~70 Hz) smooths harmonic ripple for high-pitched voices.
        lagWin.resize(kMaxOrder + 1);
        for (int k = 0; k <= kMaxOrder; ++k) {
            const double a = 2 * kPi * 70.0 * k / fsd;
            lagWin[size_t(k)] = std::exp(-0.5 * a * a);
        }
        learnLen = std::max(1L, long(std::lround(double(ExpressionEngine::kLearnSeconds) * sr)));
        reset();
    }

    void reset() {
        for (auto& b : aa) b.clear();
        std::fill(ring.begin(), ring.end(), 0.0);
        ringPos = filled = hopCount = decimPhase = 0;
        peak = lvl = 0;
        dcR = std::exp(-2.0 * kPi * 10.0 / sr); dcX1 = dcY1 = 0.0; dcInit = false;
        tA = tE = tO = 0;
        sEnv = sA = sE = sO = 0;
        invalidFrames = 0;
        for (int k = 0; k < 4; ++k) { lastSent[k] = -1; lastNum[k] = -1; since[k] = 0; }
        lastChan = -1;
        learnDial.store(-1);
        learnPos = 0; learnLast = -1;
        uiA = uiE = uiO = uiF1 = uiF2 = uiLevel = 0.0f;
        uiVoiced = false;
    }

    // Roots of the monic polynomial z^p + c[1] z^(p-1) + ... + c[p] (Aberth-Ehrlich).
    static void polyRoots(const double* c, int p, cplx* z) {
        for (int k = 0; k < p; ++k)
            z[k] = std::polar(0.9, 2 * kPi * (k + 0.25) / p + 0.13);
        for (int it = 0; it < 120; ++it) {
            double maxStep = 0;
            for (int i = 0; i < p; ++i) {
                cplx v = 1.0, dv = 0.0;
                for (int k = 1; k <= p; ++k) { dv = dv * z[i] + v; v = v * z[i] + c[k]; }
                if (std::abs(v) == 0.0) continue;
                cplx s = 0.0;
                for (int j = 0; j < p; ++j)
                    if (j != i) {
                        cplx d = z[i] - z[j];
                        if (std::abs(d) < 1e-14) d = cplx(1e-14, 1e-14);
                        s += 1.0 / d;
                    }
                cplx w;
                if (std::abs(dv) < 1e-300) w = cplx(1e-6, 1e-6);
                else {
                    const cplx ratio = v / dv;
                    const cplx den = 1.0 - ratio * s;
                    w = std::abs(den) < 1e-300 ? ratio : ratio / den;
                }
                z[i] -= w;
                maxStep = std::max(maxStep, std::abs(w));
            }
            if (maxStep < 1e-11) break;
        }
    }

    void analyze(double floorDb) {
        const int N = frameLen;
        // Oldest → newest.
        double mean = 0;
        for (int i = 0; i < N; ++i) {
            const double v = ring[size_t((ringPos + i) % N)];
            frame[size_t(i)] = v; mean += v;
        }
        mean /= N;
        double e0 = 0; int zc = 0;
        energyPrefix[0] = 0;
        for (int i = 0; i < N; ++i) {
            const double v = frame[size_t(i)] - mean;
            frame[size_t(i)] = v;
            e0 += v * v;
            energyPrefix[size_t(i + 1)] = e0;
            if (i > 0 && ((v >= 0) != (frame[size_t(i - 1)] >= 0))) ++zc;
        }
        const double rmsDb = 10.0 * std::log10(e0 / N + 1e-20);
        const double zcr = double(zc) / (N - 1);

        // ---- Voicing: normalised autocorrelation peak after the first negative excursion.
        double period = 0;
        if (e0 > 1e-12) {
            bool dipped = false;
            for (int lag = lagMin; lag <= lagMax; ++lag) {
                double acc = 0;
                const int M = N - lag;
                for (int n = 0; n < M; ++n) acc += frame[size_t(n)] * frame[size_t(n + lag)];
                const double ea = energyPrefix[size_t(M)];
                const double eb = energyPrefix[size_t(N)] - energyPrefix[size_t(lag)];
                const double r = acc / std::sqrt(ea * eb + 1e-30);
                if (!dipped) { if (r < 0) dipped = true; continue; }
                period = std::max(period, r);
            }
        }
        const double gateDb = std::max(floorDb + 6.0, -70.0);
        double conf = clamp01((period - 0.40) / 0.35);
        conf *= clamp01((rmsDb - gateDb) / 10.0);
        if (zcr > 0.55) conf = 0;
        const bool voiced = conf > 0.35;

        double F1 = 0, F2 = 0;
        if (voiced) {
            // ---- LPC: pre-emphasis, Hann window, autocorrelation.
            pre[0] = frame[0] * (1.0 - preEmph) * win[0];
            for (int i = 1; i < N; ++i) pre[size_t(i)] = (frame[size_t(i)] - preEmph * frame[size_t(i - 1)]) * win[size_t(i)];
            const int p = order;
            double R[kMaxOrder + 1] = {};
            for (int k = 0; k <= p; ++k) {
                double acc = 0;
                for (int n = k; n < N; ++n) acc += pre[size_t(n)] * pre[size_t(n - k)];
                R[k] = acc * lagWin[size_t(k)];
            }
            R[0] *= 1.0 + 1e-5;   // white-noise correction (-50 dB)
            double a[kMaxOrder + 1] = {1.0}, tmp[kMaxOrder + 1];
            double err = R[0];
            bool ok = err > 1e-20;
            for (int i = 1; ok && i <= p; ++i) {
                double acc = R[i];
                for (int j = 1; j < i; ++j) acc += a[j] * R[i - j];
                const double k = -acc / err;
                for (int j = 0; j < i; ++j) tmp[j] = a[j];
                for (int j = 1; j < i; ++j) a[j] = tmp[j] + k * tmp[i - j];
                a[i] = k;
                err *= (1.0 - k * k);
                if (!(err > 0)) ok = false;
            }
            if (ok) {
                cplx z[kMaxOrder];
                polyRoots(a, p, z);
                double cf[kMaxCand], cb[kMaxCand]; int nc = 0;
                for (int i = 0; i < p; ++i) {
                    if (z[i].imag() <= 1e-9) continue;
                    const double r = std::abs(z[i]);
                    if (!(r > 1e-6) || r >= 1.0) continue;
                    const double f = std::arg(z[i]) * fsd / (2 * kPi);
                    const double bw = -std::log(r) * fsd / kPi;
                    if (f < 150.0 || bw > 450.0) continue;
                    // insertion sort by frequency
                    int pos = nc++;
                    while (pos > 0 && cf[pos - 1] > f) { cf[pos] = cf[pos - 1]; cb[pos] = cb[pos - 1]; --pos; }
                    cf[pos] = f; cb[pos] = bw;
                }
                int i1 = -1;
                for (int i = 0; i < nc; ++i) if (cf[i] >= 200.0 && cf[i] <= 1000.0) { i1 = i; break; }
                if (i1 >= 0) {
                    for (int i = i1 + 1; i < nc; ++i)
                        if (cf[i] >= 600.0 && cf[i] <= 3000.0 && cf[i] > cf[i1] * 1.15) { F1 = cf[i1]; F2 = cf[i]; break; }
                }
            }
        }

        if (voiced && F1 > 0) {
            const double wA = gauss(F1, F2, kA);
            const double wE = std::max(gauss(F1, F2, kE), gauss(F1, F2, kEE));
            const double wO = std::max(gauss(F1, F2, kO), gauss(F1, F2, kOO));
            const double wN = std::exp(-0.5 * kNullDist * kNullDist);
            const double s = wA + wE + wO + wN;
            tA = conf * wA / s; tE = conf * wE / s; tO = conf * wO / s;
            invalidFrames = 0;
        } else if (!voiced || ++invalidFrames > 3) {
            // Unvoiced, or no plausible formants for a while: glide to zero.
            tA = tE = tO = 0;
        }
        uiF1.store(float(F1), std::memory_order_relaxed);
        uiF2.store(float(F2), std::memory_order_relaxed);
        uiVoiced.store(voiced, std::memory_order_relaxed);
    }
};

ExpressionEngine::ExpressionEngine() : impl(new Impl) { impl->prepare(44100.0); }
ExpressionEngine::~ExpressionEngine() { delete impl; }

void ExpressionEngine::prepare(double sampleRate, int /*maxBlockSize*/) { impl->prepare(sampleRate); }
void ExpressionEngine::reset() { impl->reset(); }

VowelState ExpressionEngine::state() const {
    VowelState s;
    s.a = impl->uiA.load(std::memory_order_relaxed);
    s.e = impl->uiE.load(std::memory_order_relaxed);
    s.o = impl->uiO.load(std::memory_order_relaxed);
    s.f1 = impl->uiF1.load(std::memory_order_relaxed);
    s.f2 = impl->uiF2.load(std::memory_order_relaxed);
    s.level = impl->uiLevel.load(std::memory_order_relaxed);
    s.voiced = impl->uiVoiced.load(std::memory_order_relaxed);
    return s;
}

void ExpressionEngine::requestLearn(int dial) {
    if (dial >= 0 && dial < kNumDials) impl->learnReq.store(dial);
}
int ExpressionEngine::learningDial() const { return impl->learnDial.load(std::memory_order_relaxed); }

void ExpressionEngine::process(const float* x, int n, MidiOut& out) {
    if (!x || n <= 0) return;
    Impl& m = *impl;
    const ExpressionSettings& st = settings;

    // Coefficients from (possibly changed) settings: cheap, once per block.
    const double cAtt = onePoleCoef(st.envAttackMs, m.sr);
    const double cRel = onePoleCoef(st.envReleaseMs, m.sr);
    const double cPk = std::exp(-1000.0 / (15.0 * m.sr));   // fast peak detector release
    const double cSm = onePoleCoef(st.smoothingMs, m.sr);
    const double range = std::max(1.0, double(st.ceilDb) - double(st.floorDb));
    const double floorDb = st.floorDb;
    const int interval = st.maxRateHz > 0 ? std::max(1, int(std::ceil(m.sr / st.maxRateHz))) : 1;

    const int ch = std::clamp(st.channel, 1, 16);
    if (ch != m.lastChan) { for (int k = 0; k < 4; ++k) m.lastSent[k] = -1; m.lastChan = ch; }
    const DialSettings* dial[4] = {&st.env, &st.a, &st.e, &st.o};
    bool on[4];
    int num[4], lo[4], hi[4];
    for (int k = 0; k < 4; ++k) {
        on[k] = dial[k]->on;
        num[k] = std::clamp(dial[k]->cc, 0, 127);
        lo[k] = std::clamp(dial[k]->outMin, 0, 127);
        hi[k] = std::clamp(dial[k]->outMax, 0, 127);
        if (num[k] != m.lastNum[k]) { m.lastNum[k] = num[k]; m.lastSent[k] = -1; }
    }
    // MIDI-learn request (atomic hand-over from the UI thread)
    const int req = m.learnReq.exchange(-1);
    if (req >= 0) { m.learnDial.store(req); m.learnPos = 0; m.learnLast = -1; }

    for (int i = 0; i < n; ++i) {
        // DC blocker (10 Hz one-pole high-pass, seeded with the first sample): a DC offset would otherwise hold the
        // ENV dial up (the peak detector sees |DC|).
        if (!m.dcInit) { m.dcX1 = x[i]; m.dcInit = true; }
        const double v = x[i] - m.dcX1 + m.dcR * m.dcY1;
        m.dcX1 = x[i];
        m.dcY1 = std::fabs(v) < 1e-20 ? 0.0 : v;
        // ---- level envelope
        const double av = std::fabs(v);
        m.peak = av > m.peak ? av : m.peak * cPk;
        const double db = 20.0 * std::log10(m.peak + 1e-12);
        const double L = clamp01((db - floorDb) / range);
        m.lvl += (L > m.lvl ? cAtt : cRel) * (L - m.lvl);

        // ---- anti-alias + decimate into the analysis ring
        double y = v;
        if (m.useAA) y = m.aa[2].run(m.aa[1].run(m.aa[0].run(y)));
        if (++m.decimPhase >= m.D) {
            m.decimPhase = 0;
            m.ring[size_t(m.ringPos)] = y;
            if (++m.ringPos >= m.frameLen) m.ringPos = 0;
            if (m.filled < m.frameLen) ++m.filled;
            if (++m.hopCount >= m.hop) {
                m.hopCount = 0;
                if (m.filled >= m.frameLen) m.analyze(floorDb);
            }
        }

        // ---- smoothing
        m.sEnv += cSm * (m.lvl - m.sEnv);
        m.sA += cSm * (m.tA - m.sA);
        m.sE += cSm * (m.tE - m.sE);
        m.sO += cSm * (m.tO - m.sO);

        // ---- CC output: quantise with hysteresis, send on change, rate-limited per controller
        const double vals[4] = {m.sEnv, m.sA, m.sE, m.sO};
        const int ld = m.learnDial.load(std::memory_order_relaxed);
        if (ld >= 0) {
            // MIDI-learn sweep: triangle 0 -> 127 -> 0 on the learning dial's CC only; other dials muted.
            for (int k = 0; k < 4; ++k) if (m.since[k] < interval) ++m.since[k];
            const double ph = double(m.learnPos) / double(m.learnLen);
            // 0 -> 127 over 45 %, hold 127 for 10 %, 127 -> 0 over 40 %, hold 0 (holds make sure the extremes are
            // sent even with a low maxRateHz)
            const double tri = ph < 0.45 ? ph / 0.45 : ph < 0.55 ? 1.0 : ph < 0.95 ? (0.95 - ph) / 0.40 : 0.0;
            const int q = int(std::lround(127.0 * tri));
            const bool last = m.learnPos + 1 >= m.learnLen;
            if ((q != m.learnLast && m.since[ld] >= interval) || (last && m.learnLast != 0)) {
                out.push_back(MidiEvent::cc(i, ch, num[ld], last ? 0 : q));
                m.learnLast = last ? 0 : q;
                m.since[ld] = 0;
            }
            if (++m.learnPos >= m.learnLen) {
                m.learnDial.store(-1);
                for (int k = 0; k < 4; ++k) m.lastSent[k] = -1;   // resume: re-send every enabled dial's value
            }
            continue;
        }
        for (int k = 0; k < 4; ++k) {
            if (m.since[k] < interval) ++m.since[k];
            if (!on[k] || m.since[k] < interval) continue;
            const double scaled = lo[k] + (hi[k] - lo[k]) * clamp01(vals[k]);
            const int q = int(std::lround(scaled));
            if (q == m.lastSent[k]) continue;
            // Hysteresis: ignore dithering around a quantisation boundary (except to reach the range ends).
            if (m.lastSent[k] >= 0 && q != lo[k] && q != hi[k] && std::fabs(scaled - m.lastSent[k]) < 0.7) continue;
            out.push_back(MidiEvent::cc(i, ch, num[k], q));
            m.lastSent[k] = q;
            m.since[k] = 0;
        }
    }

    m.uiA.store(float(m.sA), std::memory_order_relaxed);
    m.uiE.store(float(m.sE), std::memory_order_relaxed);
    m.uiO.store(float(m.sO), std::memory_order_relaxed);
    m.uiLevel.store(float(m.lvl), std::memory_order_relaxed);
}

} // namespace vox
