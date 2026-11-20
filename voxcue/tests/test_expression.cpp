// Tests for vox::ExpressionEngine: envelope CC, LPC formant estimation, vowel likeness CCs.
#include "TestUtil.h"
#include "vox/Expression.h"

#include <algorithm>
#include <chrono>
#include <map>
#include <string>

using namespace vox;

namespace {

struct VowelSpec { const char* name; double F[4]; char expect; };   // expect: 'A','E','O'
const VowelSpec kVowels[] = {
    {"a", {730, 1090, 2440, 3400}, 'A'},
    {"i", {270, 2290, 3010, 3500}, 'E'},
    {"u", {300,  870, 2240, 3300}, 'O'},
    {"o", {570,  840, 2410, 3300}, 'O'},
    {"e", {530, 1840, 2480, 3400}, 'E'},
};
const double kBw[4] = {80, 100, 150, 200};

// Cascade formant synthesiser: PolyBLEP sawtooth source (≈ glottal flow derivative + lip
// radiation, -6 dB/oct) through Klatt-style unity-DC-gain resonators.
std::vector<float> formantVowel(double sr, double f0, const double* F, double seconds, double rms = 0.1,
                                double vibCents = 15, unsigned seed = 7) {
    std::vector<double> y(size_t(sr * seconds));
    double ph = 0;
    std::mt19937 g(seed); std::normal_distribution<double> nd(0, 1);
    for (size_t i = 0; i < y.size(); ++i) {
        const double f = f0 * std::pow(2.0, vibCents * std::sin(2 * testsig::kPi * 5.0 * i / sr) / 1200.0);
        const double dt = f / sr;
        ph += dt; if (ph >= 1) ph -= 1;
        double s = 2 * ph - 1;
        // PolyBLEP correction at the discontinuity
        if (ph < dt) { const double t = ph / dt; s -= t + t - t * t - 1; }
        else if (ph > 1 - dt) { const double t = (ph - 1) / dt; s -= t * t + t + t + 1; }
        y[i] = -s + 0.002 * nd(g);   // falling ramp (positive pulse shape), tiny aspiration
    }
    for (int k = 0; k < 4; ++k) {
        const double T = 1.0 / sr;
        const double C = -std::exp(-2 * testsig::kPi * kBw[k] * T);
        const double B = 2 * std::exp(-testsig::kPi * kBw[k] * T) * std::cos(2 * testsig::kPi * F[k] * T);
        const double A = 1 - B - C;
        double y1 = 0, y2 = 0;
        for (auto& v : y) { const double o = A * v + B * y1 + C * y2; y2 = y1; y1 = o; v = o; }
    }
    double e = 0; for (double v : y) e += v * v;
    const double gn = rms / std::sqrt(e / y.size() + 1e-30);
    std::vector<float> r(y.size());
    for (size_t i = 0; i < y.size(); ++i) r[i] = float(y[i] * gn);
    // 10 ms fade in/out
    const size_t fade = size_t(0.01 * sr);
    for (size_t i = 0; i < fade && i < r.size(); ++i) { const float w = float(i) / fade; r[i] *= w; r[r.size() - 1 - i] *= w; }
    return r;
}

struct Ev { long t; MidiEvent e; };

// Runs a signal through the engine, collecting events with absolute timestamps and a state()
// snapshot after every block.
struct Run {
    std::vector<Ev> ev;
    std::vector<std::pair<long, VowelState>> states;   // (end sample of block, state)
    bool offsetsOk = true;
};
Run runSignal(ExpressionEngine& eng, const std::vector<float>& x, int block) {
    Run r; MidiOut out; out.reserve(4096);
    for (size_t pos = 0; pos < x.size(); pos += size_t(block)) {
        const int n = int(std::min(x.size() - pos, size_t(block)));
        out.clear();
        eng.process(x.data() + pos, n, out);
        for (auto& e : out) {
            if (e.sampleOffset < 0 || e.sampleOffset >= n) r.offsetsOk = false;
            r.ev.push_back({long(pos) + e.sampleOffset, e});
        }
        r.states.push_back({long(pos) + n, eng.state()});
    }
    return r;
}

double median(std::vector<double> v) {
    if (v.empty()) return 0;
    std::sort(v.begin(), v.end());
    return v[v.size() / 2];
}

// Last value of a CC at/before sample t (-1 if none).
int ccAt(const std::vector<Ev>& ev, int ccNum, long t) {
    int v = -1;
    for (auto& e : ev) { if (e.t > t) break; if ((e.e.status & 0xF0) == 0xB0 && e.e.data1 == ccNum) v = e.e.data2; }
    return v;
}

// ------------------------------------------------------------------------------------------
void testFormantsAndVowels() {
    std::printf("-- formant accuracy & vowel classification\n");
    std::printf("   sr     f0   vowel   F1est(ref)      F2est(ref)       a     e     o   -> dom  margin\n");
    for (double sr : {44100.0, 48000.0}) {
        for (double f0 : {120.0, 220.0}) {
            for (const auto& v : kVowels) {
                ExpressionEngine eng; eng.prepare(sr, 512);
                auto x = formantVowel(sr, f0, v.F, 1.2);
                Run r = runSignal(eng, x, 256);
                std::vector<double> f1s, f2s; double a = 0, e = 0, o = 0; int cnt = 0, voicedCnt = 0, total = 0;
                for (auto& [t, s] : r.states) {
                    if (t < long(0.4 * sr) || t > long(1.15 * sr)) continue;
                    ++total; if (s.voiced) ++voicedCnt;
                    if (s.f1 > 0) { f1s.push_back(s.f1); f2s.push_back(s.f2); }
                    a += s.a; e += s.e; o += s.o; ++cnt;
                }
                a /= cnt; e /= cnt; o /= cnt;
                const double F1 = median(f1s), F2 = median(f2s);
                char dom = a >= e && a >= o ? 'A' : (e >= o ? 'E' : 'O');
                const double best = std::max({a, e, o});
                const double second = dom == 'A' ? std::max(e, o) : dom == 'E' ? std::max(a, o) : std::max(a, e);
                std::printf("  %5.0f  %4.0f   /%s/   %6.0f (%4.0f) %+5.1f%%  %6.0f (%4.0f) %+5.1f%%  %.2f  %.2f  %.2f  -> %c   %.2f\n",
                            sr, f0, v.name, F1, v.F[0], 100 * (F1 / v.F[0] - 1), F2, v.F[1], 100 * (F2 / v.F[1] - 1),
                            a, e, o, dom, best - second);
                CHECK(voicedCnt >= total * 9 / 10);
                CHECK(dom == v.expect);
                CHECK(best - second > 0.25);
                CHECK(a + e + o <= 1.0 + 1e-6);
                const std::string nm = v.name;
                if (nm == "a" || nm == "i" || nm == "o") {
                    CHECK_NEAR(F1 / v.F[0], 1.0, 0.15);
                    CHECK_NEAR(F2 / v.F[1], 1.0, 0.15);
                }
                // CC output agrees with the dominant vowel.
                const long tEnd = long(1.1 * sr);
                const int ca = ccAt(r.ev, 20, tEnd), ce = ccAt(r.ev, 21, tEnd), co = ccAt(r.ev, 22, tEnd);
                const int cdom = v.expect == 'A' ? ca : v.expect == 'E' ? ce : co;
                CHECK(cdom > 64);
                CHECK(cdom >= std::max({ca, ce, co}));
                CHECK(r.offsetsOk);
            }
        }
    }
}

void testSilenceAndNoise() {
    std::printf("-- silence / noise\n");
    for (double sr : {44100.0, 48000.0}) {
        ExpressionEngine eng; eng.prepare(sr, 512);
        auto x = testsig::silence(sr, 1.0);
        Run r = runSignal(eng, x, 512);
        VowelState s = eng.state();
        CHECK(!s.voiced);
        CHECK_NEAR(s.a, 0, 1e-6); CHECK_NEAR(s.e, 0, 1e-6); CHECK_NEAR(s.o, 0, 1e-6);
        CHECK_NEAR(s.level, 0, 1e-6); CHECK(s.f1 == 0 && s.f2 == 0);
        for (auto& e : r.ev) CHECK(e.e.data2 == 0);   // only initial zeroes, if anything
        CHECK(r.ev.size() <= 4);

        // White noise: loud but aperiodic → unvoiced, vowel CCs stay ~0.
        ExpressionEngine eng2; eng2.prepare(sr, 512);
        std::vector<float> n(static_cast<size_t>(sr), 0.0f);
        testsig::addNoise(n, 0.1, 3);
        Run r2 = runSignal(eng2, n, 512);
        int voiced = 0; double mx = 0;
        for (auto& [t, st] : r2.states) { if (st.voiced) ++voiced; mx = std::max({mx, double(st.a), double(st.e), double(st.o)}); }
        std::printf("   sr %.0f: noise voiced frames %d/%zu, max vowel likeness %.3f\n", sr, voiced, r2.states.size(), mx);
        CHECK(voiced <= int(r2.states.size()) / 20);
        CHECK(mx < 0.1);
        CHECK(eng2.state().level > 0.5);   // envelope still tracks noise level

        // Vowel then silence: everything glides back to 0, voiced=false.
        ExpressionEngine eng3; eng3.prepare(sr, 512);
        auto y = formantVowel(sr, 140, kVowels[0].F, 0.6);
        testsig::append(y, testsig::silence(sr, 1.0));
        Run r3 = runSignal(eng3, y, 512);
        VowelState s3 = eng3.state();
        CHECK(!s3.voiced); CHECK(s3.a < 0.01 && s3.e < 0.01 && s3.o < 0.01);
        for (int cc : {11, 20, 21, 22}) CHECK(ccAt(r3.ev, cc, long(y.size())) == 0);
    }
}

void testEnvelope() {
    std::printf("-- envelope\n");
    const double sr = 48000;
    ExpressionSettings def;
    std::vector<float> x;
    const double ampsDb[3] = {-40, -24, -8};
    for (double adb : ampsDb) {
        auto seg = testsig::voice(sr, 150, 0.5, 1.0);
        double pk = 0; for (float v : seg) pk = std::max(pk, double(std::fabs(v)));
        const double g = std::pow(10.0, adb / 20) / pk;
        for (auto& v : seg) v = float(v * g);
        testsig::append(x, seg);
    }
    const long silStart = long(x.size());
    testsig::append(x, testsig::silence(sr, 1.0));
    ExpressionEngine eng; eng.prepare(sr, 256);
    eng.settings.a.on = eng.settings.e.on = eng.settings.o.on = false;
    Run r = runSignal(eng, x, 256);
    int prev = -1;
    for (int k = 0; k < 3; ++k) {
        const long t = long((0.5 * k + 0.45) * sr);
        const int cc = ccAt(r.ev, 11, t);
        const double expect = 127.0 * (ampsDb[k] - def.floorDb) / (def.ceilDb - def.floorDb);
        std::printf("   peak %+.0f dBFS -> CC11 %3d (ideal %.0f)\n", ampsDb[k], cc, expect);
        CHECK(cc > prev + 20);
        CHECK_NEAR(cc, expect, 8);
        prev = cc;
    }
    // Release: measure fall time to half and to ~0 after the signal stops.
    long tHalf = -1, tZero = -1;
    for (auto& e : r.ev) {
        if (e.t < silStart || e.e.data1 != 11) continue;
        if (tHalf < 0 && e.e.data2 <= prev / 2) tHalf = e.t - silStart;
        if (tZero < 0 && e.e.data2 == 0) tZero = e.t - silStart;
    }
    std::printf("   release (%.0f ms): CC halves after %.0f ms, reaches 0 after %.0f ms\n",
                def.envReleaseMs, tHalf * 1000 / sr, tZero * 1000 / sr);
    CHECK(tHalf > 0 && tHalf * 1000 / sr < 1.6 * (def.envReleaseMs + def.smoothingMs));
    CHECK(tZero > 0 && tZero * 1000 / sr < 6 * (def.envReleaseMs + def.smoothingMs));
    // Only CC 11 was sent; attack is fast.
    for (auto& e : r.ev) CHECK(e.e.data1 == 11 && e.e.status == 0xB0);
    long tUp = -1;
    for (auto& e : r.ev) if (e.e.data2 >= ccAt(r.ev, 11, long(0.45 * sr)) - 2) { tUp = e.t; break; }
    std::printf("   attack: within 2 of steady value after %.1f ms\n", tUp * 1000 / sr);
    CHECK(tUp >= 0 && tUp * 1000 / sr < 5 * (def.envAttackMs + def.smoothingMs));
}

void testRateAndDuplicates() {
    std::printf("-- rate limit / duplicates\n");
    for (float rate : {200.0f, 50.0f, 10.0f}) {
        const double sr = 44100;
        // Strong tremolo (4 Hz, 40 dB) on a vowel that morphs a -> i -> o: every CC keeps moving.
        std::vector<float> x;
        testsig::append(x, formantVowel(sr, 130, kVowels[0].F, 1.0));
        testsig::append(x, formantVowel(sr, 130, kVowels[1].F, 1.0));
        testsig::append(x, formantVowel(sr, 130, kVowels[3].F, 1.0));
        for (size_t i = 0; i < x.size(); ++i) x[i] *= float(std::pow(10.0, -1.0 + std::sin(2 * testsig::kPi * 4 * i / sr)));
        ExpressionEngine eng; eng.prepare(sr, 333);
        eng.settings.maxRateHz = rate;
        eng.settings.smoothingMs = 5;
        Run r = runSignal(eng, x, 333);
        std::map<int, std::vector<Ev>> per;
        for (auto& e : r.ev) per[e.e.data1].push_back(e);
        const long minGap = long(std::ceil(sr / rate));
        for (auto& [cc, evs] : per) {
            long gap = 1L << 40; int dups = 0;
            for (size_t k = 1; k < evs.size(); ++k) {
                gap = std::min(gap, evs[k].t - evs[k - 1].t);
                if (evs[k].e.data2 == evs[k - 1].e.data2) ++dups;
            }
            const double secs = double(x.size()) / sr;
            std::printf("   max %3.0f Hz: CC%d %4zu msgs (%.1f/s), min gap %.2f ms, duplicates %d\n",
                        rate, cc, evs.size(), evs.size() / secs, gap * 1000.0 / sr, dups);
            CHECK(gap >= minGap);
            CHECK(dups == 0);
            CHECK(double(evs.size()) <= secs * rate + 1);
        }
        CHECK(per.size() == 4);
        CHECK(r.offsetsOk);
    }
    // Steady input: once settled, (almost) nothing is sent.
    for (double sr : {44100.0, 48000.0}) {
        auto x = formantVowel(sr, 120, kVowels[0].F, 3.0, 0.1, 0.0);
        ExpressionEngine eng; eng.prepare(sr, 128);
        Run r = runSignal(eng, x, 128);
        int late = 0;
        for (auto& e : r.ev) if (e.t > long(1.0 * sr) && e.t < long(2.9 * sr)) ++late;
        std::printf("   steady /a/ @%.0f: %d CC msgs in 1.9 s after settling (total %zu)\n", sr, late, r.ev.size());
        CHECK(late <= 10);
    }
}

void testBlockSizesAndRouting() {
    std::printf("-- block sizes / routing\n");
    for (double sr : {44100.0, 48000.0}) {
        std::vector<float> x;
        testsig::append(x, testsig::silence(sr, 0.2));
        testsig::append(x, formantVowel(sr, 180, kVowels[0].F, 0.7));
        testsig::append(x, formantVowel(sr, 180, kVowels[1].F, 0.7));
        testsig::append(x, formantVowel(sr, 180, kVowels[2].F, 0.7));
        testsig::append(x, testsig::silence(sr, 1.2));
        std::vector<Ev> ref;
        for (int bs : {32, 64, 100, 128, 256, 333, 512, 1024}) {
            ExpressionEngine eng; eng.prepare(sr, bs);
            eng.settings.channel = 5; eng.settings.env.cc = 2; eng.settings.a.cc = 70; eng.settings.e.cc = 71; eng.settings.o.cc = 72;
            Run r = runSignal(eng, x, bs);
            CHECK(r.offsetsOk);
            for (auto& e : r.ev) {
                CHECK(e.e.status == 0xB4);
                CHECK(e.e.data1 == 2 || (e.e.data1 >= 70 && e.e.data1 <= 72));
            }
            // vowel order a -> i -> u reflected in CCs
            const long t1 = long((0.2 + 0.6) * sr), t2 = long((0.9 + 0.6) * sr), t3 = long((1.6 + 0.6) * sr);
            CHECK(ccAt(r.ev, 70, t1) > 64); CHECK(ccAt(r.ev, 71, t2) > 64); CHECK(ccAt(r.ev, 72, t3) > 64);
            CHECK(ccAt(r.ev, 2, long(x.size())) == 0);
            if (ref.empty()) { ref = r.ev; continue; }
            bool same = ref.size() == r.ev.size();
            for (size_t k = 0; same && k < ref.size(); ++k)
                same = ref[k].t == r.ev[k].t && ref[k].e.data1 == r.ev[k].e.data1 && ref[k].e.data2 == r.ev[k].e.data2;
            if (!same) std::printf("   sr %.0f block %d differs from block 32\n", sr, bs);
            CHECK(same);
        }
        std::printf("   sr %.0f: identical CC streams for blocks 32..1024 (%zu events)\n", sr, ref.size());
    }
    // Disabled outputs send nothing.
    ExpressionEngine eng; eng.prepare(44100, 256);
    eng.settings.env.on = eng.settings.a.on = eng.settings.e.on = eng.settings.o.on = false;
    Run r = runSignal(eng, formantVowel(44100, 120, kVowels[0].F, 0.5), 256);
    CHECK(r.ev.empty());
}

void testLatencyAndCpu() {
    std::printf("-- latency / CPU\n");
    const double sr = 48000;
    // Onset latency: silence -> /a/; time until CC A crosses 64.
    {
        std::vector<float> x = testsig::silence(sr, 0.3);
        const long on = long(x.size());
        testsig::append(x, formantVowel(sr, 150, kVowels[0].F, 0.5));
        ExpressionEngine eng; eng.prepare(sr, 64);
        Run r = runSignal(eng, x, 64);
        long t = -1;
        for (auto& e : r.ev) if (e.e.data1 == 20 && e.e.data2 >= 64) { t = e.t - on; break; }
        std::printf("   onset -> CC A >= 64: %.1f ms\n", t * 1000 / sr);
        CHECK(t > 0 && t * 1000 / sr < 120);
    }
    // Vowel change latency: /a/ -> /o/; time until O CC exceeds A CC.
    {
        std::vector<float> x = formantVowel(sr, 150, kVowels[0].F, 0.6, 0.1, 15, 1);
        const long sw = long(x.size());
        auto y = formantVowel(sr, 150, kVowels[3].F, 0.6, 0.1, 15, 2);
        testsig::append(x, y);
        ExpressionEngine eng; eng.prepare(sr, 64);
        Run r = runSignal(eng, x, 64);
        long t = -1;
        for (long s = sw; s < long(x.size()); s += 32)
            if (ccAt(r.ev, 22, s) > ccAt(r.ev, 20, s)) { t = s - sw; break; }
        std::printf("   /a/ -> /o/ switch: O overtakes A after %.1f ms\n", t * 1000 / sr);
        CHECK(t > 0 && t * 1000 / sr < 120);
    }
    // CPU
    for (double fs : {44100.0, 48000.0, 96000.0}) {
        std::vector<float> x;
        for (int k = 0; k < 2; ++k) for (auto& v : kVowels) testsig::append(x, formantVowel(fs, 120 + 40 * k, v.F, 1.0));
        ExpressionEngine eng; eng.prepare(fs, 256);
        MidiOut out; out.reserve(1 << 16);
        auto t0 = std::chrono::steady_clock::now();
        for (size_t pos = 0; pos + 256 <= x.size(); pos += 256) { out.clear(); eng.process(x.data() + pos, 256, out); }
        auto t1 = std::chrono::steady_clock::now();
        const double secs = double(x.size()) / fs;
        const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
        std::printf("   %.0f Hz: %.2f ms CPU per second of audio (%.3f%% of real time)\n", fs, ms / secs, ms / secs / 10.0);
        CHECK(ms / secs < 50.0);
    }
}


// F43: per-dial on/off and output range (incl. inverted).
void testDialRanges() {
    std::printf("-- per-dial range / on-off\n");
    const double sr = 48000;
    ExpressionSettings def;
    CHECK(def.env.on && def.env.cc == 11 && def.a.cc == 20 && def.e.cc == 21 && def.o.cc == 22);
    CHECK(def.env.outMin == 0 && def.env.outMax == 127 && def.o.outMin == 0 && def.o.outMax == 127);
    std::vector<float> x = testsig::silence(sr, 0.2);
    testsig::append(x, formantVowel(sr, 150, kVowels[0].F, 1.0, 0.3));   // loud /a/
    const long aEnd = long(x.size());
    testsig::append(x, testsig::silence(sr, 1.5));
    ExpressionEngine eng; eng.prepare(sr, 128);
    eng.settings.env.outMin = 20; eng.settings.env.outMax = 100;
    eng.settings.a.outMin = 127; eng.settings.a.outMax = 0;      // inverted
    eng.settings.e.on = false;
    eng.settings.o.outMin = 40; eng.settings.o.outMax = 60;
    Run r = runSignal(eng, x, 128);
    int envMin = 999, envMax = -1, aMin = 999, oMin = 999, oMax = -1, eCount = 0;
    for (auto& e : r.ev) {
        const int v = e.e.data2;
        if (e.e.data1 == 11) { envMin = std::min(envMin, v); envMax = std::max(envMax, v); }
        if (e.e.data1 == 20) aMin = std::min(aMin, v);
        if (e.e.data1 == 21) ++eCount;
        if (e.e.data1 == 22) { oMin = std::min(oMin, v); oMax = std::max(oMax, v); }
    }
    const int aDuring = ccAt(r.ev, 20, aEnd - long(0.05 * sr));
    std::printf("   env %d..%d (range 20..100), A inverted: during /a/ %d, after %d; O %d..%d (40..60); E msgs %d\n",
                envMin, envMax, aDuring, ccAt(r.ev, 20, long(x.size())), oMin, oMax, eCount);
    CHECK(envMin >= 20 && envMax <= 100 && envMax > 80);
    CHECK(ccAt(r.ev, 11, long(x.size())) == 20);
    CHECK(aDuring < 50);
    CHECK(ccAt(r.ev, 20, long(x.size())) == 127);
    CHECK(oMin >= 40 && oMax <= 60);
    CHECK(eCount == 0);
    // out-of-range settings are clamped, not wrapped
    ExpressionEngine e2; e2.prepare(sr, 128);
    e2.settings.env.outMin = -50; e2.settings.env.outMax = 500; e2.settings.env.cc = 300;
    Run r2 = runSignal(e2, x, 128);
    for (auto& e : r2.ev) if (e.e.data1 == 127) CHECK(e.e.data2 <= 127);
    CHECK(ccAt(r2.ev, 127, aEnd) > 100);
}

// F44: MAP / MIDI-learn sweep.
void testLearn() {
    std::printf("-- MIDI learn helper\n");
    const double sr = 48000;
    const int block = 128;
    auto x = formantVowel(sr, 150, kVowels[0].F, 3.0, 0.1, 0.0);
    ExpressionEngine eng; eng.prepare(sr, block);
    eng.settings.o.on = false;     // learning works for a dial that is switched off, too
    CHECK(eng.learningDial() == -1);
    eng.requestLearn(7); eng.requestLearn(-1);   // ignored
    const long tReq = long(1.0 * sr) / block * block;
    std::vector<Ev> ev;
    MidiOut out;
    bool sawLearning = false, offsetsOk = true;
    for (long pos = 0; pos < long(x.size()); pos += block) {
        if (pos == tReq) eng.requestLearn(kDialO);
        out.clear();
        eng.process(x.data() + pos, block, out);
        for (auto& e : out) { if (e.sampleOffset < 0 || e.sampleOffset >= block) offsetsOk = false; ev.push_back({pos + e.sampleOffset, e}); }
        if (pos > tReq && pos < tReq + long(0.9 * sr) && eng.learningDial() == kDialO) sawLearning = true;
    }
    CHECK(offsetsOk && sawLearning);
    CHECK(eng.learningDial() == -1);
    const long tEnd = tReq + long(ExpressionEngine::kLearnSeconds * sr);
    std::vector<int> sweep;
    int others = 0; long lastT = -1, minGap = 1L << 40;
    for (auto& e : ev) {
        if (e.t < tReq || e.t >= tEnd) continue;
        if (e.e.data1 != 22) { ++others; continue; }
        if (lastT >= 0) minGap = std::min(minGap, e.t - lastT);
        lastT = e.t;
        sweep.push_back(e.e.data2);
    }
    int peakIdx = 0;
    for (size_t k = 0; k < sweep.size(); ++k) if (sweep[k] > sweep[size_t(peakIdx)]) peakIdx = int(k);
    bool upMono = true, downMono = true;
    for (int k = 1; k <= peakIdx; ++k) if (sweep[size_t(k)] < sweep[size_t(k - 1)]) upMono = false;
    for (size_t k = size_t(peakIdx) + 1; k < sweep.size(); ++k) if (sweep[k] > sweep[k - 1]) downMono = false;
    std::printf("   sweep on CC22: %zu msgs, first %d, peak %d, last %d, min gap %.2f ms, other CCs during sweep %d\n",
                sweep.size(), sweep.empty() ? -1 : sweep.front(), sweep.empty() ? -1 : sweep[size_t(peakIdx)],
                sweep.empty() ? -1 : sweep.back(), minGap * 1000.0 / sr, others);
    CHECK(others == 0);
    CHECK(sweep.size() > 60);
    CHECK(!sweep.empty() && sweep.front() <= 2 && sweep[size_t(peakIdx)] == 127 && sweep.back() == 0);
    CHECK(upMono && downMono);
    CHECK(minGap >= long(std::ceil(sr / ExpressionSettings{}.maxRateHz)));
    // afterwards: normal output resumes and enabled dials re-send their values promptly; CC22 (off) stays silent
    int resent[3] = {0, 0, 0}, o22 = 0;
    for (auto& e : ev) {
        if (e.t < tEnd) continue;
        if (e.e.data1 == 22) ++o22;
        if (e.t < tEnd + long(0.02 * sr)) { if (e.e.data1 == 11) ++resent[0]; if (e.e.data1 == 20) ++resent[1]; if (e.e.data1 == 21) ++resent[2]; }
    }
    CHECK(resent[0] && resent[1] && resent[2]);
    CHECK(o22 == 0);
    CHECK(ccAt(ev, 20, long(x.size())) > 64);   // /a/ still reported after the sweep
}

} // namespace

int main() {
    testFormantsAndVowels();
    testSilenceAndNoise();
    testEnvelope();
    testRateAndDuplicates();
    testBlockSizesAndRouting();
    testLatencyAndCpu();
    testDialRanges();
    testLearn();
    TEST_MAIN_END();
}
