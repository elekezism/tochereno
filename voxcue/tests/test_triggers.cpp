// Tests for the beatbox trigger engine (onset detection + features + k-NN).
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

#include "TestUtil.h"
#include "vox/Triggers.h"

using namespace vox;

namespace {
constexpr double SR = 48000.0;

// Portable deterministic RNG (mt19937 output is specified by the standard; distributions are not).
struct Rng {
    std::mt19937 g;
    explicit Rng(unsigned s) : g(s) {}
    double uni() { return (g() + 0.5) / 4294967296.0; }               // (0,1)
    double range(double a, double b) { return a + (b - a) * uni(); }
    double noise() { return 2.0 * uni() - 1.0; }                        // uniform -1..1
    int irange(int a, int b) { return a + int(g() % unsigned(b - a + 1)); }
};

// RBJ biquad
struct Biquad {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    static Biquad make(int type, double f, double q) { // 0 = LP, 1 = HP, 2 = BP (0 dB peak)
        Biquad b;
        const double w = 2 * testsig::kPi * f / SR, c = std::cos(w), al = std::sin(w) / (2 * q), a0 = 1 + al;
        if (type == 0) { b.b0 = (1 - c) / 2; b.b1 = 1 - c; b.b2 = (1 - c) / 2; }
        else if (type == 1) { b.b0 = (1 + c) / 2; b.b1 = -(1 + c); b.b2 = (1 + c) / 2; }
        else { b.b0 = al; b.b1 = 0; b.b2 = -al; }
        b.b0 /= a0; b.b1 /= a0; b.b2 /= a0; b.a1 = -2 * c / a0; b.a2 = (1 - al) / a0;
        return b;
    }
    double run(double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
};

enum Sound { Kick = 0, Snare = 1, Hat = 2, Beep = 3 };
const char* kNames[] = {"kick", "snare", "hat", "beep"};

// One mouth-like hit with random level (+-6 dB), pitch (+-10 %) and a little noise.
std::vector<float> makeHit(Sound s, Rng& r) {
    const double lvl = std::pow(10.0, r.range(-6, 6) / 20.0);
    const double pitch = r.range(0.9, 1.1);
    std::vector<float> y;
    if (s == Kick) {
        y.resize(size_t(0.16 * SR));
        double ph = 0;
        for (size_t i = 0; i < y.size(); ++i) {
            const double t = i / SR;
            const double f = pitch * (45.0 + 15.0 * std::exp(-t / 0.03));
            ph += 2 * testsig::kPi * f / SR;
            const double body = std::sin(ph) * std::exp(-t / 0.045) * std::min(1.0, t / 0.001);
            const double click = r.noise() * std::exp(-t / 0.0006);
            y[i] = float(lvl * (0.55 * body + 0.35 * click));
        }
    } else if (s == Snare) {
        y.resize(size_t(0.15 * SR));
        Biquad hp = Biquad::make(1, 1000 * pitch, 0.7), lp = Biquad::make(0, 4000 * pitch, 0.7);
        double ph = 0;
        for (size_t i = 0; i < y.size(); ++i) {
            const double t = i / SR;
            ph += 2 * testsig::kPi * 180.0 * pitch / SR;
            const double nz = lp.run(hp.run(r.noise())) * std::exp(-t / 0.045);
            const double body = std::sin(ph) * std::exp(-t / 0.03) * std::min(1.0, t / 0.001);
            y[i] = float(lvl * (0.6 * nz + 0.2 * body));
        }
    } else if (s == Hat) {
        y.resize(size_t(0.06 * SR));
        Biquad h1 = Biquad::make(1, 6500 * pitch, 0.7), h2 = Biquad::make(1, 6500 * pitch, 0.7);
        for (size_t i = 0; i < y.size(); ++i) {
            const double t = i / SR;
            y[i] = float(lvl * 0.5 * h2.run(h1.run(r.noise())) * std::exp(-t / 0.012));
        }
    } else { // pure 1 kHz beep, short attack, 100 ms
        y.resize(size_t(0.10 * SR));
        for (size_t i = 0; i < y.size(); ++i) {
            const double t = i / SR;
            y[i] = float(lvl * 0.3 * std::sin(2 * testsig::kPi * 1000.0 * pitch * t) * std::min(1.0, t / 0.002) * std::exp(-t / 0.08));
        }
    }
    for (auto& v : y) v += float(0.0015 * r.noise());   // a little noise
    return y;
}

struct Ev { int64_t t; MidiEvent e; };

// Feed a signal in random block sizes; collect events with absolute timestamps; checks offsets are in range.
std::vector<Ev> run(TriggerEngine& te, const std::vector<float>& sig, Rng& r, bool& offsetsOk, int minB = 64, int maxB = 512) {
    std::vector<Ev> evs;
    MidiOut out; out.reserve(64);
    size_t p = 0;
    while (p < sig.size()) {
        const int n = int(std::min<size_t>(size_t(r.irange(minB, maxB)), sig.size() - p));
        out.clear();
        te.process(sig.data() + p, n, out);
        int prev = 0;
        for (const auto& e : out) {
            if (e.sampleOffset < 0 || e.sampleOffset >= n || e.sampleOffset < prev) offsetsOk = false;
            prev = e.sampleOffset;
            evs.push_back({int64_t(p) + e.sampleOffset, e});
        }
        p += size_t(n);
    }
    return evs;
}

bool isOn(const MidiEvent& e) { return (e.status & 0xF0) == 0x90 && e.data2 > 0; }
bool isOff(const MidiEvent& e) { return (e.status & 0xF0) == 0x80 || ((e.status & 0xF0) == 0x90 && e.data2 == 0); }

const int kNotes[3] = {36, 38, 42};

void setupSlots(TriggerEngine& te) {
    for (int s = 0; s < 3; ++s) { te.slots[s].name = kNames[s]; te.slots[s].note = kNotes[s]; }
}

void train(TriggerEngine& te, Rng& r, int perSlot) {
    for (int s = 0; s < 3; ++s) {
        te.armTraining(s);
        std::vector<float> sig = testsig::silence(SR, 0.2);
        for (int k = 0; k < perSlot; ++k) { testsig::append(sig, makeHit(Sound(s), r)); testsig::append(sig, testsig::silence(SR, 0.3)); }
        bool ok = true;
        auto evs = run(te, sig, r, ok);
        CHECK(evs.empty());   // no MIDI while training
        te.armTraining(-1);
        CHECK(te.examplesIn(s) == perSlot);
    }
    CHECK(te.trainingSlot() == -1);
}

struct Seq { std::vector<float> sig; std::vector<int64_t> start; std::vector<int> kind; };

Seq makeSequence(Rng& r, int hits, int numKinds = 3) {
    Seq q;
    q.sig = testsig::silence(SR, 0.3);
    for (int h = 0; h < hits; ++h) {
        const int k = r.irange(0, numKinds - 1);
        std::vector<float> hit = makeHit(Sound(k), r);
        const size_t gap = size_t(r.range(0.150, 0.400) * SR);
        q.start.push_back(int64_t(q.sig.size()));
        q.kind.push_back(k);
        std::vector<float> seg(gap, 0.f);
        for (size_t i = 0; i < std::min(gap, hit.size()); ++i) seg[i] = hit[i];
        testsig::append(q.sig, seg);
    }
    testsig::append(q.sig, testsig::silence(SR, 0.5));
    // a constant low noise floor (-66 dBFS RMS)
    Rng nr(4242);
    for (auto& v : q.sig) v += float(0.0005 * 1.7 * nr.noise());
    return q;
}

struct Score { int correct = 0, matched = 0, missed = 0, doubles = 0, spurious = 0; double latMean = 0, latMax = 0; bool pairsOk = true; };

Score evaluate(const Seq& q, const std::vector<Ev>& evs) {
    Score sc;
    std::vector<int> count(q.start.size(), 0);
    double latSum = 0;
    int latN = 0;
    for (size_t i = 0; i < evs.size(); ++i) {
        if (!isOn(evs[i].e)) continue;
        // match to hit whose start precedes it within 40 ms
        int best = -1;
        for (size_t h = 0; h < q.start.size(); ++h)
            if (evs[i].t >= q.start[h] && evs[i].t - q.start[h] <= int64_t(0.040 * SR)) best = int(h);
        if (best < 0) { ++sc.spurious; continue; }
        if (++count[size_t(best)] > 1) { ++sc.doubles; continue; }
        ++sc.matched;
        if (evs[i].e.data1 == kNotes[q.kind[size_t(best)]]) ++sc.correct;
        const double lat = (evs[i].t - q.start[size_t(best)]) * 1000.0 / SR;
        latSum += lat; ++latN; sc.latMax = std::max(sc.latMax, lat);
        // the next event on this note must be a note-off
        bool found = false;
        for (size_t j = i + 1; j < evs.size(); ++j)
            if (evs[j].e.data1 == evs[i].e.data1) { found = isOff(evs[j].e); break; }
        if (!found) sc.pairsOk = false;
    }
    for (int c : count) if (c == 0) ++sc.missed;
    // every off must be preceded by an on
    int ons = 0, offs = 0;
    for (const auto& e : evs) { if (isOn(e.e)) ++ons; else if (isOff(e.e)) ++offs; }
    if (ons != offs) sc.pairsOk = false;
    sc.latMean = latN ? latSum / latN : 0;
    return sc;
}

void report(const char* tag, const Score& sc, int hits) {
    std::printf("[%s] hits=%d matched=%d correct=%d (%.1f%%) missed=%d doubles=%d spurious=%d latency mean=%.2f ms max=%.2f ms pairsOk=%d\n",
                tag, hits, sc.matched, sc.correct, 100.0 * sc.correct / hits, sc.missed, sc.doubles, sc.spurious, sc.latMean, sc.latMax, int(sc.pairsOk));
}
} // namespace

static void testClassification() {
    TriggerEngine te;
    te.prepare(SR, 512);
    setupSlots(te);
    Rng r(12345);
    train(te, r, 5);

    std::printf("latencySamples = %d (%.2f ms)\n", te.latencySamples(), te.latencySamples() * 1000.0 / SR);
    CHECK(te.latencySamples() > 0 && te.latencySamples() <= int(0.030 * SR));

    for (int trial = 0; trial < 3; ++trial) {
        Rng rs(777 + unsigned(trial) * 31);
        Seq q = makeSequence(rs, 60);
        bool offsOk = true;
        auto t0 = std::chrono::steady_clock::now();
        auto evs = run(te, q.sig, rs, offsOk);
        auto t1 = std::chrono::steady_clock::now();
        Score sc = evaluate(q, evs);
        report(trial == 0 ? "main" : "extra", sc, 60);
        const double secs = double(q.sig.size()) / SR;
        const double cpu = std::chrono::duration<double>(t1 - t0).count();
        std::printf("  CPU: %.3f ms per second of audio (%.4f%% of real time)\n", cpu * 1000.0 / secs, 100.0 * cpu / secs);
        CHECK(offsOk);
        CHECK(sc.missed == 0);
        CHECK(sc.doubles == 0);
        CHECK(sc.spurious == 0);
        CHECK(sc.pairsOk);
        CHECK(sc.correct >= 57);           // >= 95 %
        CHECK(sc.latMax <= 30.0);
        for (const auto& e : evs) if (isOn(e.e)) { CHECK((e.e.status & 0x0F) == 9); CHECK(e.e.data2 >= 20 && e.e.data2 <= 127); }
    }
    CHECK(te.lastFired() >= 0 && te.lastFired() < 3);
    CHECK(te.lastConfidence() > 0.f && te.lastConfidence() <= 1.f);
}

static void testFeaturesMatchLive() {
    TriggerEngine te;
    te.prepare(SR, 256);
    Rng r(99);
    std::vector<float> hit = makeHit(Snare, r);
    std::vector<float> sig = testsig::silence(SR, 0.1);
    testsig::append(sig, hit);
    testsig::append(sig, testsig::silence(SR, 0.1));
    te.armTraining(0);
    MidiOut out;
    for (size_t p = 0; p < sig.size(); p += 256) te.process(sig.data() + p, int(std::min<size_t>(256, sig.size() - p)), out);
    te.armTraining(-1);
    CHECK(out.empty());
    CHECK(te.examplesIn(0) == 1);
    if (te.examplesIn(0) == 1) {
        std::vector<float> f = te.featuresFor(hit.data(), int(hit.size()));
        CHECK(f.size() == te.slots[0].examples[0].size());
        double maxDiff = 0;
        for (size_t i = 0; i < f.size() && i < te.slots[0].examples[0].size(); ++i)
            maxDiff = std::max(maxDiff, double(std::fabs(f[i] - te.slots[0].examples[0][i])));
        std::printf("featuresFor vs live max diff = %g (dim %zu)\n", maxDiff, f.size());
        CHECK(maxDiff < 1e-4);
    }
    // total training cap (one long pass)
    te.clearSlot(0);
    CHECK(te.examplesIn(0) == 0);
    te.settings.examplesPerPass = 40;
    te.armTraining(1);
    std::vector<float> many = testsig::silence(SR, 0.1);
    for (int k = 0; k < 40; ++k) { testsig::append(many, makeHit(Kick, r)); testsig::append(many, testsig::silence(SR, 0.25)); }
    for (size_t p = 0; p < many.size(); p += 512) te.process(many.data() + p, int(std::min<size_t>(512, many.size() - p)), out);
    CHECK(te.examplesIn(1) == 32);
    CHECK(te.trainingSlot() == -1);   // disarmed itself when the slot was full
    // the same at other windows
    for (float w : {8.f, 19.3f, 25.f}) {
        te.settings.windowMs = w;
        te.reset();   // fresh detector state, as featuresFor() assumes
        te.armTraining(2);
        MidiOut o2;
        for (size_t p = 0; p < sig.size(); p += 256) te.process(sig.data() + p, int(std::min<size_t>(256, sig.size() - p)), o2);
        te.armTraining(-1);
        CHECK(te.examplesIn(2) == 1);
        if (te.examplesIn(2) == 1) {
            std::vector<float> f = te.featuresFor(hit.data(), int(hit.size()));
            double maxDiff = 0;
            for (size_t i = 0; i < f.size(); ++i) maxDiff = std::max(maxDiff, double(std::fabs(f[i] - te.slots[2].examples[0][i])));
            if (maxDiff >= 1e-4) std::printf("window %.1f: featuresFor vs live max diff %g\n", double(w), maxDiff);
            CHECK(maxDiff < 1e-4);
            CHECK_NEAR(te.slots[2].trainedWindowMs, w, 1e-4);
        }
        te.clearSlot(2);
    }
}

static void testSilenceAndGate() {
    TriggerEngine te;
    te.prepare(SR, 512);
    setupSlots(te);
    Rng r(555);
    // untrained: hits produce nothing
    {
        Seq q = makeSequence(r, 10);
        bool ok = true;
        auto evs = run(te, q.sig, r, ok);
        CHECK(evs.empty());
        CHECK(te.lastFired() == -1);
    }
    train(te, r, 5);
    {
        std::vector<float> z = testsig::silence(SR, 3.0);
        bool ok = true;
        CHECK(run(te, z, r, ok).empty());
    }
    {
        // low-level noise (about -55 dBFS RMS) and a quiet hit train well below the -45 dB gate
        std::vector<float> nz = testsig::silence(SR, 3.0);
        testsig::addNoise(nz, 0.0018, 7);
        for (int k = 0; k < 10; ++k) {
            std::vector<float> h = makeHit(Snare, r);
            for (size_t i = 0; i < h.size(); ++i) nz[size_t(0.2 * SR) + size_t(k) * size_t(0.25 * SR) + i] += h[i] * 0.003f;
        }
        bool ok = true;
        auto evs = run(te, nz, r, ok);
        std::printf("below-gate noise: %zu events\n", evs.size());
        CHECK(evs.empty());
    }
}

static void testMinMatch() {
    TriggerEngine te;
    te.prepare(SR, 512);
    setupSlots(te);
    Rng r(2024);
    train(te, r, 5);

    std::printf("default minMatch = %.2f\n", double(TriggerSettings{}.minMatch));
    // Similarities of trained-class hits vs. an untrained 1 kHz beep
    float minTrained = 1.f, maxBeep = 0.f;
    double sumT = 0, sumB = 0;
    int nT = 0, nB = 0;
    te.settings.minMatch = 0.f;
    for (int k = 0; k < 30; ++k) {
        const Sound s = Sound(k % 4);
        std::vector<float> sig = makeHit(s, r);
        testsig::append(sig, testsig::silence(SR, 0.25));
        bool ok = true;
        auto evs = run(te, sig, r, ok);
        const float c = te.lastConfidence();
        if (s == Beep) { maxBeep = std::max(maxBeep, c); sumB += c; ++nB; }
        else { minTrained = std::min(minTrained, c); sumT += c; ++nT; }
    }
    std::printf("similarity: trained min=%.3f mean=%.3f | beep max=%.3f mean=%.3f\n", minTrained, sumT / nT, maxBeep, sumB / nB);
    CHECK(maxBeep < 0.5f);
    CHECK(minTrained > 0.5f);

    te.settings.minMatch = 0.5f;
    int beepOns = 0, trainedOns = 0;
    for (int k = 0; k < 20; ++k) {
        const Sound s = Sound(k % 4);
        std::vector<float> sig = makeHit(s, r);
        testsig::append(sig, testsig::silence(SR, 0.25));
        bool ok = true;
        auto evs = run(te, sig, r, ok);
        for (const auto& e : evs) if (isOn(e.e)) { if (s == Beep) ++beepOns; else ++trainedOns; }
    }
    std::printf("minMatch=0.5: beep note-ons=%d, trained note-ons=%d/15\n", beepOns, trainedOns);
    CHECK(beepOns == 0);
    CHECK(trainedOns == 15);
}

// ignoreSung (round 4): onsets during / just after a sustained sung tone are ignored unless clearly percussive.
static void testIgnoreSung() {
    std::printf("-- ignoreSung\n");
    TriggerEngine te;
    te.prepare(SR, 512);
    setupSlots(te);
    Rng r(99);
    train(te, r, 5);
    CHECK(TriggerSettings{}.ignoreSung);
    auto take = [&](double hitGainDb, double gapSec) {
        std::vector<float> sig = testsig::silence(SR, 0.1);
        auto v = testsig::voice(SR, 196.0, 0.5, 0.1);       // sustained sung G3 (~ -26 dBFS RMS)
        testsig::append(sig, v);
        testsig::append(sig, testsig::silence(SR, gapSec));
        auto h = makeHit(Kick, r);
        for (auto& x : h) x = float(x * std::pow(10.0, hitGainDb / 20.0));
        testsig::append(sig, h);
        testsig::append(sig, testsig::silence(SR, 0.3));
        return sig;
    };
    auto ons = [&](const std::vector<float>& sig) {
        te.reset();
        bool ok = true;
        int n = 0;
        for (const auto& e : run(te, sig, r, ok)) n += isOn(e.e);
        return n;
    };
    const auto soft = take(-12.0, 0.12), loud = take(6.0, 0.12), late = take(-12.0, 0.45);
    te.settings.ignoreSung = true;
    const int softOn = ons(soft);
    const int suppressed = te.sungSuppressed();
    const int loudOn = ons(loud), lateOn = ons(late);
    te.settings.ignoreSung = false;
    const int softOff = ons(soft);
    std::printf("   kick 120 ms after a sung note: %d (ignoreSung, %d ignored) vs %d (off); accented: %d; 450 ms later: %d\n", softOn,
                suppressed, softOff, loudOn, lateOn);
    // (The abrupt start of the test tone itself is an onset before any sung context exists, so it fires in all runs.)
    CHECK(softOff == 2);
    CHECK(softOn == softOff - 1 && suppressed == 1);   // the kick right after the note is ignored
    CHECK(loudOn == softOff);   // a clear percussive transient well above the voice still fires
    CHECK(lateOn == softOff);   // outside the 300 ms sung context
    te.settings.ignoreSung = true;
}

static void testSerialize() {
    TriggerEngine a;
    a.prepare(SR, 512);
    setupSlots(a);
    a.slots[1].name = "snare with spaces: ok";
    a.slots[2].enabled = true;
    Rng r(31337);
    train(a, r, 5);
    const std::string s = a.serialize();
    std::printf("serialized size = %zu bytes\n", s.size());

    TriggerEngine b;
    b.prepare(SR, 512);
    CHECK(b.deserialize(s));
    for (int i = 0; i < kMaxTriggerSlots; ++i) {
        CHECK(b.slots[i].name == a.slots[i].name);
        CHECK(b.slots[i].note == a.slots[i].note);
        CHECK(b.slots[i].enabled == a.slots[i].enabled);
        CHECK(b.examplesIn(i) == a.examplesIn(i));
    }
    CHECK(b.serialize() == s);

    Rng rs(8080);
    Seq q = makeSequence(rs, 30);
    Rng ra(1), rb(1);
    bool ok = true;
    auto ea = run(a, q.sig, ra, ok), eb = run(b, q.sig, rb, ok);
    CHECK(ok);
    CHECK(ea.size() == eb.size() && !ea.empty());
    bool same = ea.size() == eb.size();
    for (size_t i = 0; same && i < ea.size(); ++i)
        same = ea[i].t == eb[i].t && ea[i].e.status == eb[i].e.status && ea[i].e.data1 == eb[i].e.data1 && ea[i].e.data2 == eb[i].e.data2;
    CHECK(same);

    // garbage must be rejected and leave state untouched
    const char* bad[] = {"", "hello", "VOXTRIG 3 17 8\nend\n", "VOXTRIG 1 16 8\nend\n", "VOXTRIG 1 17 9\n",
                         "VOXTRIG 1 17 1\nslot 0 36 1 1 4:kick\n1 2 3\nend\n", "VOXTRIG 1 17 1\nslot 9 36 1 0 1:x\nend\n",
                         "VOXTRIG 1 17 1\nslot 0 300 1 0 1:x\nend\n", "VOXTRIG 1 17 1\nslot 0 36 1 0 99:x\nend\n",
                         "VOXTRIG 1 17 1\nslot 0 36 1 0 1:x\n"};
    for (const char* g : bad) CHECK(!b.deserialize(g));
    std::string trunc = s.substr(0, s.size() / 2);
    CHECK(!b.deserialize(trunc));
    std::string corrupt = s; corrupt[corrupt.size() / 3] = 'z';
    CHECK(!b.deserialize(corrupt));
    CHECK(b.serialize() == s);
    std::string rnd(500, ' ');
    Rng g(5);
    for (int k = 0; k < 200; ++k) { for (auto& c : rnd) c = char(g.irange(1, 255)); CHECK(!b.deserialize(rnd)); }
    CHECK(b.serialize() == s);
}

static void testAllNotesOff() {
    TriggerEngine te;
    te.prepare(SR, 512);
    setupSlots(te);
    Rng r(4);
    train(te, r, 3);
    te.settings.noteLengthMs = 500.f;
    std::vector<float> sig = makeHit(Kick, r);
    testsig::append(sig, testsig::silence(SR, 0.05));
    MidiOut out;
    te.process(sig.data(), int(sig.size()), out);
    int ons = 0;
    for (const auto& e : out) if (isOn(e)) ++ons;
    CHECK(ons == 1);
    out.clear();
    te.allNotesOff(out, 7);
    CHECK(out.size() == 1 && isOff(out[0]) && out[0].sampleOffset == 7);
    out.clear();
    std::vector<float> z = testsig::silence(SR, 1.0);
    te.process(z.data(), int(z.size()), out);
    CHECK(out.empty());   // the pending note-off was cancelled
}


// Accuracy / latency vs. feature window length (F47 low-latency option).
static Score scoreAt(float windowMs, int trial, TriggerEngine* trained = nullptr) {
    TriggerEngine local;
    TriggerEngine& te = trained ? *trained : local;
    if (!trained) {
        te.settings.windowMs = windowMs;
        te.prepare(SR, 512);
        setupSlots(te);
        Rng r(12345);
        train(te, r, 5);
    }
    Rng rs(777 + unsigned(trial) * 31);
    Seq q = makeSequence(rs, 60);
    bool offsOk = true;
    auto evs = run(te, q.sig, rs, offsOk);
    CHECK(offsOk);
    return evaluate(q, evs);
}

static void testWindowAccuracy() {
    std::printf("-- accuracy vs window length (3 sounds, 5 training hits each, 3 x 60 hits)\n");
    std::printf("   window  latencySamples   trial accuracies          latency mean/max\n");
    const float windows[] = {8.f, 10.f, 12.f, 14.f, 16.f, 19.3f, 25.f};
    for (float w : windows) {
        TriggerEngine te;
        te.settings.windowMs = w;
        te.prepare(SR, 512);
        CHECK(te.latencySamples() == int(std::lround(w * 0.001 * SR)));
        int worst = 60, total = 0;
        double latMean = 0, latMax = 0;
        char buf[64] = {0};
        int off = 0;
        for (int trial = 0; trial < 3; ++trial) {
            Score sc = scoreAt(w, trial);
            worst = std::min(worst, sc.correct);
            total += sc.correct;
            latMean += sc.latMean / 3; latMax = std::max(latMax, sc.latMax);
            off += std::snprintf(buf + off, sizeof(buf) - size_t(off), "%5.1f%% ", 100.0 * sc.correct / 60);
            CHECK(sc.missed == 0 && sc.doubles == 0 && sc.spurious == 0 && sc.pairsOk);
            CHECK(sc.latMax <= w + 2.0);
        }
        std::printf("   %5.1f ms  %5d (%5.2f ms)  %s  %5.2f / %5.2f ms  overall %.1f%%\n", double(w), te.latencySamples(),
                    te.latencySamples() * 1000.0 / SR, buf, latMean, latMax, 100.0 * total / 180);
        if (std::fabs(w - kTriggerDefaultWindowMs) < 1e-3f) CHECK(worst >= 57);   // default: >= 95 % on every trial
        if (std::fabs(w - 12.f) < 1e-3f) CHECK(worst >= 54);                      // 12 ms: >= 90 %
        if (w >= kTriggerDefaultWindowMs) CHECK(worst >= 57);
    }
    TriggerEngine d;
    std::printf("   default windowMs = %.1f ms, latencySamples = %d\n", double(d.settings.windowMs), d.latencySamples());
    CHECK(d.settings.windowMs == kTriggerDefaultWindowMs);
    // out-of-range values are clamped
    d.settings.windowMs = 2.f;  CHECK(d.latencySamples() == int(std::lround(0.008 * SR)));
    d.settings.windowMs = 90.f; CHECK(d.latencySamples() == int(std::lround(0.025 * SR)));
}

// Examples recorded at one window length are not used at another (needsRetrain) and are replaced on retraining.
static void testWindowMismatch() {
    std::printf("-- window mismatch\n");
    TriggerEngine te;
    te.settings.windowMs = 19.3f;
    te.prepare(SR, 512);
    setupSlots(te);
    Rng r(12345);
    train(te, r, 5);
    for (int s = 0; s < 3; ++s) { CHECK(!te.needsRetrain(s)); CHECK_NEAR(te.slots[s].trainedWindowMs, 19.3, 1e-4); }
    CHECK(!te.needsRetrain(5));   // empty slot never needs retraining

    // What reusing mismatched examples would give (for the record): pretend they were recorded at the new window.
    const float pairs[][2] = {{19.3f, 12.f}, {25.f, 8.f}, {8.f, 25.f}, {12.f, 8.f}};
    for (const auto& pr : pairs) {
        TriggerEngine src;
        src.settings.windowMs = pr[0];
        src.prepare(SR, 512);
        setupSlots(src);
        Rng rt(12345);
        train(src, rt, 5);
        TriggerEngine fake;
        fake.prepare(SR, 512);
        CHECK(fake.deserialize(src.serialize()));
        fake.settings.windowMs = pr[1];
        for (int s = 0; s < 3; ++s) { CHECK(fake.needsRetrain(s)); fake.slots[s].trainedWindowMs = pr[1]; }
        int correct = 0, missed = 0;
        for (int trial = 0; trial < 3; ++trial) { Score sc = scoreAt(pr[1], trial, &fake); correct += sc.correct; missed += sc.missed; }
        std::printf("   trained at %4.1f ms, played at %4.1f ms (if examples were reused): %.1f%% correct, %d missed\n",
                    double(pr[0]), double(pr[1]), 100.0 * correct / 180, missed);
    }

    te.settings.windowMs = 12.f;
    for (int s = 0; s < 3; ++s) CHECK(te.needsRetrain(s));
    {
        Rng rs(1);
        Seq q = makeSequence(rs, 10);
        bool ok = true;
        CHECK(run(te, q.sig, rs, ok).empty());   // stale slots are ignored
    }
    // retrain slot 0 at 12 ms: old examples are discarded
    te.armTraining(0);
    std::vector<float> sig = testsig::silence(SR, 0.2);
    for (int k = 0; k < 3; ++k) { testsig::append(sig, makeHit(Kick, r)); testsig::append(sig, testsig::silence(SR, 0.3)); }
    bool ok = true;
    CHECK(run(te, sig, r, ok).empty());
    te.armTraining(-1);
    CHECK(te.examplesIn(0) == 3);
    CHECK(!te.needsRetrain(0) && te.needsRetrain(1));
    CHECK_NEAR(te.slots[0].trainedWindowMs, 12.0, 1e-4);
    // tolerance: 0.2 ms away is still compatible
    te.settings.windowMs = 12.2f;
    CHECK(!te.needsRetrain(0));
    // back at 19.3 ms the untouched slots work again
    te.settings.windowMs = 19.3f;
    CHECK(te.needsRetrain(0) && !te.needsRetrain(1) && !te.needsRetrain(2));
    {
        std::vector<float> s2 = makeHit(Hat, r);
        testsig::append(s2, testsig::silence(SR, 0.2));
        bool ok2 = true;
        auto evs = run(te, s2, r, ok2);
        int ons = 0;
        for (const auto& e : evs) if (isOn(e.e)) { ++ons; CHECK(e.e.data1 == 42); }
        CHECK(ons == 1);
    }
}

// F35: a training pass records up to examplesPerPass examples, then disarms; total cap 32.
static void testTrainingPasses() {
    std::printf("-- training passes\n");
    TriggerEngine te;
    te.prepare(SR, 512);
    setupSlots(te);
    CHECK(te.settings.examplesPerPass == 12);
    Rng r(77);
    std::vector<float> sig = testsig::silence(SR, 0.2);
    for (int k = 0; k < 15; ++k) { testsig::append(sig, makeHit(Kick, r)); testsig::append(sig, testsig::silence(SR, 0.25)); }
    const int expectTotal[3] = {12, 24, 32};
    const int expectPass[3] = {12, 12, 8};
    for (int pass = 0; pass < 3; ++pass) {
        te.armTraining(0);
        CHECK(te.trainingSlot() == 0 && te.examplesThisPass() == 0);
        bool ok = true;
        auto evs = run(te, sig, r, ok);
        int ons = 0;
        for (const auto& e : evs) if (isOn(e.e)) ++ons;
        std::printf("   pass %d: %d examples this pass, %d total, armed=%d, note-ons after auto-disarm=%d\n", pass + 1,
                    te.examplesThisPass(), te.examplesIn(0), te.trainingSlot(), ons);
        CHECK(te.trainingSlot() == -1);
        CHECK(te.examplesThisPass() == expectPass[pass]);
        CHECK(te.examplesIn(0) == expectTotal[pass]);
        CHECK(ons == 15 - expectPass[pass]);   // after disarming, the remaining kicks play slot 0
    }
    te.armTraining(0);   // full slot: first hit disarms without adding
    bool ok = true;
    run(te, sig, r, ok);
    CHECK(te.examplesIn(0) == 32 && te.trainingSlot() == -1 && te.examplesThisPass() == 0);
}

// F35/F40: consistency / confusion feedback.
static void testFeedback() {
    std::printf("-- training feedback\n");
    TriggerEngine te;
    te.prepare(SR, 512);
    setupSlots(te);
    for (int s = 0; s < kMaxTriggerSlots; ++s) CHECK(te.consistency(s) == 0.f && te.mostConfusedWith(s) == -1);
    Rng r(4321);
    train(te, r, 8);
    for (int s = 0; s < 3; ++s) {
        std::printf("   slot %d (%s): consistency %.2f, most confused with %d", s, kNames[s], double(te.consistency(s)), te.mostConfusedWith(s));
        for (int t = 0; t < 3; ++t) if (t != s) std::printf("  conf(%d,%d)=%.3f", s, t, double(te.confusion(s, t)));
        std::printf("\n");
        CHECK(te.consistency(s) > 0.4f);
        for (int t = 0; t < 3; ++t) if (t != s) { CHECK(te.confusion(s, t) < 0.15f); CHECK(te.confusion(s, t) == te.confusion(t, s)); }
        CHECK(te.mostConfusedWith(s) >= 0 && te.mostConfusedWith(s) < 3 && te.mostConfusedWith(s) != s);
    }
    // slot 3: the kick again -> confused with slot 0
    // slot 4: a sloppy mix of all three sounds -> low consistency
    for (int s = 3; s <= 4; ++s) {
        te.armTraining(s);
        std::vector<float> sig = testsig::silence(SR, 0.2);
        for (int k = 0; k < 9; ++k) { testsig::append(sig, makeHit(s == 3 ? Kick : Sound(k % 3), r)); testsig::append(sig, testsig::silence(SR, 0.3)); }
        bool ok = true;
        run(te, sig, r, ok);
        CHECK(te.examplesIn(s) == 9);
    }
    std::printf("   slot 3 (kick again): consistency %.2f, conf(3,0)=%.2f, most confused with %d\n", double(te.consistency(3)),
                double(te.confusion(3, 0)), te.mostConfusedWith(3));
    std::printf("   slot 4 (mixed):      consistency %.2f, conf(4,0)=%.2f conf(4,1)=%.2f conf(4,2)=%.2f\n", double(te.consistency(4)),
                double(te.confusion(4, 0)), double(te.confusion(4, 1)), double(te.confusion(4, 2)));
    CHECK(te.confusion(3, 0) > 0.6f);
    CHECK(te.mostConfusedWith(3) == 0 && te.mostConfusedWith(0) == 3);
    CHECK(te.consistency(4) < 0.3f);
    CHECK(te.consistency(4) < 0.5f * std::min({te.consistency(0), te.consistency(1), te.consistency(2)}));
    // disabling a slot removes it from confusion (after the next block)
    te.slots[3].enabled = false;
    MidiOut out;
    std::vector<float> z(256, 0.f);
    te.process(z.data(), 256, out);
    CHECK(te.confusion(0, 3) == 0.f && te.mostConfusedWith(3) == -1 && te.mostConfusedWith(0) != 3);
    CHECK(te.consistency(3) > 0.f);   // consistency still reported for a disabled slot
    // clearing resets feedback
    te.clearSlot(4);
    te.process(z.data(), 256, out);
    CHECK(te.consistency(4) == 0.f && te.confusion(4, 0) == 0.f);
    // out-of-range queries are harmless
    CHECK(te.consistency(-1) == 0.f && te.consistency(99) == 0.f && te.confusion(-1, 2) == 0.f && te.mostConfusedWith(42) == -1);
}

// Per-slot velocity (F38) and sensitivity-shaped velocity curve (F39).
static void testVelocity() {
    std::printf("-- velocity\n");
    TriggerEngine te;
    te.prepare(SR, 512);
    setupSlots(te);
    Rng r(606);
    train(te, r, 5);
    te.slots[1].dynamicVelocity = false;
    te.slots[1].fixedVelocity = 77;
    {
        Rng rs(9);
        Seq q = makeSequence(rs, 30);
        bool ok = true;
        auto evs = run(te, q.sig, rs, ok);
        int snare = 0, distinctOther = 0, lastV = -1;
        for (const auto& e : evs) {
            if (!isOn(e.e)) continue;
            if (e.e.data1 == 38) { ++snare; CHECK(e.e.data2 == 77); }
            else { if (lastV >= 0 && e.e.data2 != lastV) ++distinctOther; lastV = e.e.data2; }
        }
        CHECK(snare > 3);
        CHECK(distinctOther > 3);   // other slots still dynamic
    }
    // global master switch off: all fixed; slot value 0 falls back to the global fixedVelocity
    te.settings.dynamicVelocity = false;
    te.settings.fixedVelocity = 64;
    te.slots[0].fixedVelocity = 0;
    {
        Rng rs(10);
        Seq q = makeSequence(rs, 30);
        bool ok = true;
        auto evs = run(te, q.sig, rs, ok);
        for (const auto& e : evs) {
            if (!isOn(e.e)) continue;
            const int expect = e.e.data1 == 36 ? 64 : e.e.data1 == 38 ? 77 : 110;
            CHECK(e.e.data2 == expect);
        }
    }
    te.settings.dynamicVelocity = true;
    // sensitivity: velocity spread for the same kicks at -24 .. -4 dBFS peak
    int prevSpread = -1;
    for (float sens : {0.0f, 0.2f, 0.5f, 0.8f, 1.0f}) {
        te.settings.sensitivity = sens;
        int vmin = 128, vmax = -1, n = 0;
        Rng rk(55);
        for (int k = 0; k < 6; ++k) {
            std::vector<float> h = makeHit(Kick, rk);
            float pk = 0; for (float v : h) pk = std::max(pk, std::fabs(v));
            const float g = float(std::pow(10.0, (-24.0 + 4.0 * k) / 20.0)) / pk;
            for (auto& v : h) v *= g;
            std::vector<float> sig = testsig::silence(SR, 0.1);
            testsig::append(sig, h);
            testsig::append(sig, testsig::silence(SR, 0.3));
            bool ok = true;
            for (const auto& e : run(te, sig, rk, ok)) if (isOn(e.e)) { vmin = std::min<int>(vmin, e.e.data2); vmax = std::max<int>(vmax, e.e.data2); ++n; }
        }
        std::printf("   sensitivity %.1f: %d hits, velocity %d..%d (spread %d)\n", double(sens), n, vmin, vmax, vmax - vmin);
        CHECK(n == 6);
        CHECK(vmax - vmin > prevSpread);
        if (sens == 0.0f) CHECK(vmin >= 100);
        prevSpread = vmax - vmin;
    }
}

static void testSerializeV2Fields() {
    std::printf("-- serialization v2 fields / v1 compatibility\n");
    TriggerEngine a;
    a.prepare(SR, 512);
    setupSlots(a);
    Rng r(1);
    train(a, r, 3);
    a.slots[2].dynamicVelocity = false;
    a.slots[2].fixedVelocity = 33;
    a.slots[4].fixedVelocity = 0;
    const std::string s = a.serialize();
    CHECK(s.rfind("VOXTRIG 2 ", 0) == 0);
    TriggerEngine b;
    CHECK(b.deserialize(s));
    for (int i = 0; i < kMaxTriggerSlots; ++i) {
        CHECK(b.slots[i].dynamicVelocity == a.slots[i].dynamicVelocity);
        CHECK(b.slots[i].fixedVelocity == a.slots[i].fixedVelocity);
        CHECK(b.slots[i].trainedWindowMs == a.slots[i].trainedWindowMs);
    }
    CHECK(b.serialize() == s);
    // feedback available after load once audio runs
    MidiOut out; std::vector<float> z(64, 0.f);
    b.process(z.data(), 64, out);
    for (int i = 0; i < 3; ++i) CHECK_NEAR(b.consistency(i), a.consistency(i), 1e-6);

    // a version-1 string (no velocity / window fields; examples recorded at 19.3 ms)
    std::string v1 = "VOXTRIG 1 17 2\nslot 0 40 1 2 4:kick\n";
    for (int e = 0; e < 2; ++e) {
        for (int d = 0; d < 17; ++d) v1 += (d ? " " : "") + std::to_string(a.slots[0].examples[size_t(e)][size_t(d)]);
        v1 += "\n";
    }
    v1 += "slot 3 50 0 0 0:\nend\n";
    TriggerEngine c;
    CHECK(c.deserialize(v1));
    CHECK(c.slots[0].note == 40 && c.slots[0].name == "kick" && c.examplesIn(0) == 2 && c.slots[0].dynamicVelocity && c.slots[0].fixedVelocity == 110);
    CHECK_NEAR(c.slots[0].trainedWindowMs, kTriggerLegacyWindowMs, 1e-6);
    CHECK(c.slots[3].note == 50 && !c.slots[3].enabled && c.slots[3].trainedWindowMs == 0.f);
    CHECK(c.needsRetrain(0));             // default window differs from the legacy one
    c.settings.windowMs = kTriggerLegacyWindowMs;
    CHECK(!c.needsRetrain(0));
    CHECK(c.serialize().rfind("VOXTRIG 2 ", 0) == 0);

    const char* bad[] = {"VOXTRIG 3 17 1\nend\n",
                         "VOXTRIG 2 17 1\nslot 0 36 1 2 110 12 0 1:x\nend\n",      // dyn not 0/1
                         "VOXTRIG 2 17 1\nslot 0 36 1 1 300 12 0 1:x\nend\n",      // fixed velocity
                         "VOXTRIG 2 17 1\nslot 0 36 1 1 110 -5 0 1:x\nend\n",      // window
                         "VOXTRIG 2 17 1\nslot 0 36 1 1 110 nan 0 1:x\nend\n",
                         "VOXTRIG 2 17 1\nslot 0 36 1 0 1:x\nend\n"};              // v1 slot line in a v2 file
    for (const char* g : bad) CHECK(!b.deserialize(g));
    CHECK(b.deserialize("VOXTRIG 2 17 1\nslot 0 36 1 1 0 12 0 1:x\nend\n"));
}

int main() {
    testFeaturesMatchLive();
    testClassification();
    testSilenceAndGate();
    testMinMatch();
    testIgnoreSung();
    testSerialize();
    testAllNotesOff();
    testWindowAccuracy();
    testWindowMismatch();
    testTrainingPasses();
    testFeedback();
    testVelocity();
    testSerializeV2Fields();
    TEST_MAIN_END();
}
