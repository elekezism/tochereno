// Tests for Scales, PitchTracker (YIN), NoteTracker, Chords and KeyDetector.
#include "TestUtil.h"
#include "vox/Chords.h"
#include "vox/NoteTracker.h"
#include "vox/PitchTracker.h"
#include "vox/Scales.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <string>

using namespace vox;

namespace {

struct TimedEvent { long t; MidiEvent ev; };

bool isOn(const MidiEvent& e)   { return (e.status & 0xF0) == 0x90 && e.data2 > 0; }
bool isOff(const MidiEvent& e)  { return (e.status & 0xF0) == 0x80 || ((e.status & 0xF0) == 0x90 && e.data2 == 0); }
bool isBend(const MidiEvent& e) { return (e.status & 0xF0) == 0xE0; }
int bendValue(const MidiEvent& e) { return int(e.data1) | (int(e.data2) << 7); }

// Run a signal through PitchTracker + NoteTracker in blocks; events get absolute sample times.
std::vector<TimedEvent> runNotes(const std::vector<float>& x, double sr, const NoteSettings& ns, int block = 256) {
    PitchTracker pt; pt.prepare(sr, block);
    NoteTracker nt; nt.prepare(sr); nt.settings = ns;
    std::vector<PitchTracker::Estimate> est; est.reserve(64);
    MidiOut out;
    std::vector<TimedEvent> all;
    for (size_t pos = 0; pos < x.size(); pos += size_t(block)) {
        const int n = int(std::min<size_t>(size_t(block), x.size() - pos));
        est.clear(); out.clear();
        pt.process(x.data() + pos, n, est);
        nt.process(est, out);
        for (auto& e : out) {
            CHECK(e.sampleOffset >= 0 && e.sampleOffset < n);
            all.push_back({long(pos) + e.sampleOffset, e});
        }
    }
    return all;
}

std::vector<TimedEvent> onsOf(const std::vector<TimedEvent>& v) {
    std::vector<TimedEvent> r;
    for (auto& e : v) if (isOn(e.ev)) r.push_back(e);
    return r;
}
int countOffs(const std::vector<TimedEvent>& v) {
    int c = 0; for (auto& e : v) if (isOff(e.ev)) ++c; return c;
}

double centsErr(double hz, double ref) { return 1200.0 * std::log2(hz / ref); }

// Median of voiced estimates after the first `skipSec`.
double medianHz(const std::vector<float>& x, double sr, double skipSec, float* meanConf = nullptr) {
    PitchTracker pt; pt.prepare(sr, 512);
    std::vector<PitchTracker::Estimate> est; std::vector<PitchTracker::Estimate> all;
    for (size_t pos = 0; pos < x.size(); pos += 512) {
        est.clear();
        pt.process(x.data() + pos, int(std::min<size_t>(512, x.size() - pos)), est);
        for (auto& e : est) all.push_back(e);
    }
    const size_t skip = size_t(skipSec * sr / 128.0);
    std::vector<double> hz; double conf = 0; int nc = 0;
    for (size_t i = skip; i < all.size(); ++i) {
        conf += all[i].confidence; ++nc;
        if (all[i].hz > 0) hz.push_back(all[i].hz);
    }
    if (meanConf) *meanConf = nc ? float(conf / nc) : 0.0f;
    if (hz.empty()) return 0;
    std::sort(hz.begin(), hz.end());
    return hz[hz.size() / 2];
}

void testScales() {
    CHECK(int(Scale::Count) == 14);
    for (int i = 0; i < int(Scale::Count); ++i) {
        CHECK(scaleName(Scale(i)) != nullptr);
        const auto& st = scaleSteps(Scale(i));
        CHECK(!st.empty() && st[0] == 0);
        for (size_t k = 1; k < st.size(); ++k) CHECK(st[k] > st[k - 1] && st[k] < 12);
    }
    CHECK(scaleSteps(Scale::Major) == (std::vector<int>{0, 2, 4, 5, 7, 9, 11}));
    CHECK(inScale(60, 0, Scale::Major) && !inScale(61, 0, Scale::Major));
    CHECK(inScale(57, 9, Scale::NaturalMinor) && inScale(48, 9, Scale::NaturalMinor) && !inScale(56, 9, Scale::NaturalMinor));
    CHECK(snapToScale(66.4f, 0, Scale::Major) == 67);
    CHECK(snapToScale(65.6f, 0, Scale::Major) == 65);
    CHECK(snapToScale(66.0f, 0, Scale::Major) == 67);        // tie -> upwards
    CHECK(snapToScale(66.0f, 0, Scale::Major, 65) == 65);    // tie -> towards prev
    CHECK(snapToScale(61.2f, 0, Scale::Chromatic) == 61);
    CHECK(snapToScale(63.4f, 0, Scale::MajorPentatonic) == 64);
}

void testYinAccuracy() {
    const double rates[] = {44100.0, 48000.0};
    const double freqs[] = {82.0, 110.0, 220.0, 440.0, 880.0};
    for (double sr : rates) for (double f : freqs) {
        auto x = testsig::voice(sr, f, 0.6);
        float conf = 0;
        const double hz = medianHz(x, sr, 0.1, &conf);
        const double err = hz > 0 ? centsErr(hz, f) : 1e9;
        if (std::fabs(err) > 10.0) std::printf("  YIN %g Hz @ %g: got %g (%+.2f c)\n", f, sr, hz, err);
        CHECK(std::fabs(err) < 10.0);
        CHECK(conf > 0.8f);
    }
    // Per-estimate accuracy at 220 Hz / 48k (not only the median).
    {
        PitchTracker pt; pt.prepare(48000, 256);
        auto x = testsig::voice(48000, 220, 0.5);
        std::vector<PitchTracker::Estimate> est;
        pt.process(x.data(), int(x.size()), est);
        double worst = 0;
        for (size_t i = est.size() / 3; i < est.size(); ++i) worst = std::max(worst, std::fabs(centsErr(est[i].hz, 220)));
        CHECK(worst < 10.0);
        CHECK(pt.latencySamples() >= 2 * int(48000 / 60.0) && pt.latencySamples() <= 2048);
    }
}

void testUnvoiced() {
    const double sr = 48000;
    // Silence
    {
        PitchTracker pt; pt.prepare(sr, 512);
        auto x = testsig::silence(sr, 0.3);
        std::vector<PitchTracker::Estimate> est;
        pt.process(x.data(), int(x.size()), est);
        CHECK(!est.empty());
        for (auto& e : est) { CHECK(e.hz == 0.0f); CHECK(e.confidence < 0.2f); CHECK(e.rmsDb < -90.0f); }
    }
    // White noise
    {
        PitchTracker pt; pt.prepare(sr, 512);
        auto x = testsig::silence(sr, 0.5);
        testsig::addNoise(x, 0.1, 7);
        std::vector<PitchTracker::Estimate> est;
        pt.process(x.data(), int(x.size()), est);
        double conf = 0; int n = 0;
        for (size_t i = est.size() / 4; i < est.size(); ++i) { conf += est[i].confidence; ++n; }
        CHECK(conf / n < 0.5);
        // ...and the note tracker stays silent on noise.
        NoteSettings ns;
        auto ev = runNotes(x, sr, ns);
        CHECK(onsOf(ev).empty());
    }
}

void testSteadyNote() {
    for (double sr : {44100.0, 48000.0}) {
        auto x = testsig::voice(sr, 220.0, 0.8);
        testsig::append(x, testsig::silence(sr, 0.3));
        NoteSettings ns;
        auto ev = runNotes(x, sr, ns);
        auto ons = onsOf(ev);
        CHECK(ons.size() == 1);
        if (!ons.empty()) { CHECK(ons[0].ev.data1 == 57); CHECK(ons[0].ev.data2 >= 30); CHECK((ons[0].ev.status & 0x0F) == 0); }
        CHECK(countOffs(ev) == 1);
        // off after the on, and after the tone ended
        for (auto& e : ev) if (isOff(e.ev)) CHECK(e.t > long(0.8 * sr));
    }
    // Block-size independence (odd small blocks and large blocks), plus noise robustness.
    for (int block : {37, 1024, 4096}) {
        const double sr = 48000;
        auto x = testsig::voice(sr, 196.0, 0.8);
        testsig::addNoise(x, 0.01, 3);
        testsig::append(x, testsig::silence(sr, 0.3));
        NoteSettings ns;
        auto ev = runNotes(x, sr, ns, block);
        auto ons = onsOf(ev);
        CHECK(ons.size() == 1);
        if (!ons.empty()) CHECK(ons[0].ev.data1 == 55);
        CHECK(countOffs(ev) == 1);
    }
    // Octave shift, fixed velocity, channel
    {
        const double sr = 48000;
        auto x = testsig::voice(sr, 440.0, 0.5);
        NoteSettings ns; ns.octaveShift = -1; ns.dynamicVelocity = false; ns.fixedVelocity = 77; ns.channel = 3;
        auto ons = onsOf(runNotes(x, sr, ns));
        CHECK(ons.size() == 1);
        if (!ons.empty()) { CHECK(ons[0].ev.data1 == 57); CHECK(ons[0].ev.data2 == 77); CHECK(ons[0].ev.status == 0x92); }
    }
    // Dynamic velocity rises with level
    {
        const double sr = 48000;
        NoteSettings ns;
        auto quiet = onsOf(runNotes(testsig::voice(sr, 330, 0.4, 0.02), sr, ns));
        auto loud = onsOf(runNotes(testsig::voice(sr, 330, 0.4, 0.5), sr, ns));
        CHECK(quiet.size() == 1 && loud.size() == 1);
        if (quiet.size() == 1 && loud.size() == 1) CHECK(loud[0].ev.data2 > quiet[0].ev.data2 + 20);
    }
}

void testSequence() {
    const double sr = 48000;
    std::vector<float> x;
    testsig::append(x, testsig::voice(sr, 220.00, 0.4));   // A3 57
    testsig::append(x, testsig::voice(sr, 261.63, 0.4));   // C4 60
    testsig::append(x, testsig::voice(sr, 329.63, 0.4));   // E4 64
    testsig::append(x, testsig::silence(sr, 0.3));
    NoteSettings ns;
    auto ev = runNotes(x, sr, ns);
    auto ons = onsOf(ev);
    CHECK(ons.size() == 3);
    if (ons.size() == 3) { CHECK(ons[0].ev.data1 == 57); CHECK(ons[1].ev.data1 == 60); CHECK(ons[2].ev.data1 == 64); }
    CHECK(countOffs(ev) == 3);
    // Legato: each note-off of the previous note shares the sampleOffset/time of the next note-on.
    for (size_t i = 1; i < ons.size(); ++i) {
        bool found = false;
        for (size_t k = 0; k < ev.size(); ++k)
            if (isOn(ev[k].ev) && ev[k].t == ons[i].t && k > 0 && isOff(ev[k - 1].ev) && ev[k - 1].t == ons[i].t) found = true;
        CHECK(found);
    }
}

void testVibrato() {
    for (double sr : {44100.0, 48000.0}) {
        auto x = testsig::voice(sr, 220.0, 1.5, 0.3, 30.0);
        testsig::append(x, testsig::silence(sr, 0.2));
        NoteSettings ns; ns.keyLock = false;
        auto ev = runNotes(x, sr, ns);
        CHECK(onsOf(ev).size() == 1);
        ns.keyLock = true; ns.scale = Scale::Major;
        CHECK(onsOf(runNotes(x, sr, ns)).size() == 1);
    }
}

void testKeyLock() {
    const double sr = 48000;
    NoteSettings ns; ns.keyLock = true; ns.root = 0; ns.scale = Scale::Major;
    auto ons = onsOf(runNotes(testsig::voice(sr, midiToHz(66.4f), 0.5), sr, ns));
    CHECK(ons.size() == 1);
    if (!ons.empty()) CHECK(ons[0].ev.data1 == 67);
    ons = onsOf(runNotes(testsig::voice(sr, midiToHz(65.6f), 0.5), sr, ns));
    CHECK(ons.size() == 1);
    if (!ons.empty()) CHECK(ons[0].ev.data1 == 65);
    // Chromatic (keyLock off) keeps F#.
    ns.keyLock = false;
    ons = onsOf(runNotes(testsig::voice(sr, midiToHz(66.2f), 0.5), sr, ns));
    CHECK(ons.size() == 1);
    if (!ons.empty()) CHECK(ons[0].ev.data1 == 66);
}

int lastBend(const std::vector<TimedEvent>& ev) {
    int b = 8192;
    for (auto& e : ev) if (isBend(e.ev)) b = bendValue(e.ev);
    return b;
}

void testBends() {
    const double sr = 48000;
    NoteSettings ns; ns.keyLock = false; ns.bend = BendMode::Exact; ns.bendRangeSemis = 2;
    // In tune -> centre
    {
        auto ev = runNotes(testsig::voice(sr, 440.0, 0.6), sr, ns);
        CHECK(onsOf(ev).size() == 1);
        CHECK_NEAR(lastBend(ev), 8192, 100);
    }
    // +50 cents -> half a semitone away from the held note (either 69 or 70): |bend-8192| ~ 2048
    {
        auto ev = runNotes(testsig::voice(sr, 440.0 * std::pow(2.0, 50.0 / 1200.0), 0.6), sr, ns);
        auto ons = onsOf(ev);
        CHECK(ons.size() == 1);
        const int b = lastBend(ev);
        CHECK_NEAR(std::abs(b - 8192), 2048, 150);
        if (!ons.empty()) CHECK((ons[0].ev.data1 == 69) == (b > 8192));
        // every bend message precedes / follows a note-on in a sane order: first event is the note-on
        // (bend already centred), bends only after it
        bool seenOn = false, bendBeforeOn = false;
        for (auto& e : ev) { if (isOn(e.ev)) seenOn = true; if (isBend(e.ev) && !seenOn) bendBeforeOn = true; }
        CHECK(!bendBeforeOn);
    }
    // Assisted: +20 cents (inside dead zone) is pulled strongly towards centre; +45 cents is not
    {
        NoteSettings a = ns; a.bend = BendMode::Assisted;
        auto ev = runNotes(testsig::voice(sr, 440.0 * std::pow(2.0, 20.0 / 1200.0), 0.8), sr, a);
        const int exact20 = int(std::lround(0.20 / 2.0 * 8192));
        CHECK(std::abs(lastBend(ev) - 8192) < exact20 / 2);
        ev = runNotes(testsig::voice(sr, 440.0 * std::pow(2.0, 45.0 / 1200.0), 0.8), sr, a);
        const int b45 = std::abs(lastBend(ev) - 8192);
        CHECK(b45 > 900 && b45 < 1900);
    }
    // Bend is reset to centre before the next note-on.
    {
        std::vector<float> x;
        testsig::append(x, testsig::voice(sr, 440.0 * std::pow(2.0, 30.0 / 1200.0), 0.4));
        testsig::append(x, testsig::voice(sr, 523.25, 0.4));
        auto ev = runNotes(x, sr, ns);
        auto ons = onsOf(ev);
        CHECK(ons.size() == 2);
        int bendAtSecondOn = -1;
        for (auto& e : ev) { if (isBend(e.ev)) bendAtSecondOn = bendValue(e.ev); if (isOn(e.ev) && e.ev.data1 == 72) break; }
        CHECK(bendAtSecondOn == 8192);
    }
}

void testChordTracker() {
    const double sr = 48000;
    NoteSettings ns; ns.keyLock = true; ns.scale = Scale::Major; ns.chordsOn = true;
    std::vector<float> x;
    testsig::append(x, testsig::voice(sr, midiToHz(60), 0.4));
    testsig::append(x, testsig::voice(sr, midiToHz(62), 0.4));
    testsig::append(x, testsig::silence(sr, 0.2));
    auto ev = runNotes(x, sr, ns);
    std::vector<int> ons;
    for (auto& e : onsOf(ev)) ons.push_back(e.ev.data1);
    CHECK(ons == (std::vector<int>{60, 64, 67, 62, 65, 69}));
    CHECK(countOffs(ev) == 6);
}

void testChords() {
    ChordSettings cs;
    CHECK(chordFor(60, 0, Scale::Major, cs) == (std::vector<int>{60, 64, 67}));   // I
    CHECK(chordFor(62, 0, Scale::Major, cs) == (std::vector<int>{62, 65, 69}));   // ii
    CHECK(chordFor(64, 0, Scale::Major, cs) == (std::vector<int>{64, 67, 71}));   // iii
    CHECK(chordFor(67, 0, Scale::Major, cs) == (std::vector<int>{67, 71, 74}));   // V
    CHECK(chordFor(71, 0, Scale::Major, cs) == (std::vector<int>{71, 74, 77}));   // vii dim
    CHECK(chordFor(69, 9, Scale::NaturalMinor, cs) == (std::vector<int>{69, 72, 76}));   // Am i
    CHECK(chordFor(64, 9, Scale::HarmonicMinor, cs) == (std::vector<int>{64, 68, 71}));  // E major V in A harm.
    CHECK(chordFor(60, 0, Scale::Chromatic, cs) == (std::vector<int>{60, 64, 67}));
    CHECK(chordFor(57, 9, Scale::MinorPentatonic, cs) == (std::vector<int>{57, 60, 64}));
    ChordSettings v7 = cs; v7.degree[4] = ChordQuality::Dom7;
    CHECK(chordFor(67, 0, Scale::Major, v7) == (std::vector<int>{67, 71, 74, 77}));   // V7
    ChordSettings ii7 = cs; ii7.degree[1] = ChordQuality::Min7;
    CHECK(chordFor(62, 0, Scale::Major, ii7) == (std::vector<int>{62, 65, 69, 72}));  // ii7
    ChordSettings sus = cs; sus.degree[0] = ChordQuality::Sus4;
    CHECK(chordFor(60, 0, Scale::Major, sus) == (std::vector<int>{60, 65, 67}));
    ChordSettings inv = cs; inv.inversion = 1;
    CHECK(chordFor(60, 0, Scale::Major, inv) == (std::vector<int>{52, 55, 60}));
    inv.inversion = 2;
    CHECK(chordFor(60, 0, Scale::Major, inv) == (std::vector<int>{55, 60, 64}));
    ChordSettings bass = cs; bass.includeRootBass = true;
    CHECK(chordFor(60, 0, Scale::Major, bass) == (std::vector<int>{48, 60, 64, 67}));
    ChordSettings open = cs; open.voicing = Voicing::Open;
    CHECK(chordFor(60, 0, Scale::Major, open) == (std::vector<int>{60, 67, 76}));
    ChordSettings spread = cs; spread.voicing = Voicing::Spread;
    CHECK(chordFor(60, 0, Scale::Major, spread) == (std::vector<int>{60, 79, 88}));
    // Clamping, dedupe, always contains the note
    CHECK(chordFor(126, 0, Scale::Chromatic, cs) == (std::vector<int>{118, 121, 126}));
    ChordSettings pw = cs; pw.degree[0] = ChordQuality::Power; pw.inversion = 2;
    auto p = chordFor(60, 0, Scale::Major, pw);
    CHECK(std::find(p.begin(), p.end(), 60) != p.end());
    for (size_t i = 1; i < p.size(); ++i) CHECK(p[i] > p[i - 1]);
    for (int n = 0; n < 128; ++n) for (int s = 0; s < int(Scale::Count); ++s) {
        ChordSettings all = cs; all.voicing = Voicing::Spread; all.includeRootBass = true; all.inversion = 3;
        auto c = chordFor(n, 5, Scale(s), all);
        CHECK(std::find(c.begin(), c.end(), n) != c.end());
        for (int v : c) CHECK(v >= 0 && v <= 127);
    }
    CHECK(std::string(chordQualityName(ChordQuality::Dom7)) == "Dom7");
}

void testKeyDetector() {
    KeyDetector kd;
    int root; bool minor; float conf;
    kd.best(root, minor, conf);
    CHECK(conf == 0.0f);
    // A natural minor melody, emphasising A/C/E and ending on A.
    const int am[] = {57, 59, 60, 62, 64, 65, 67, 69, 64, 60, 57, 69, 64, 57, 72, 69, 57};
    const float dur[] = {1.0f, 0.25f, 0.5f, 0.25f, 0.75f, 0.25f, 0.25f, 1.0f, 0.5f, 0.5f, 1.0f, 0.5f, 0.5f, 1.0f, 0.25f, 0.5f, 1.5f};
    for (size_t i = 0; i < sizeof(am) / sizeof(am[0]); ++i) kd.addNote(am[i], dur[i]);
    kd.best(root, minor, conf);
    CHECK(root == 9); CHECK(minor); CHECK(conf > 0.6f);

    kd.reset();
    const int cmaj[] = {60, 64, 67, 72, 67, 64, 60, 64, 67, 60};
    for (int n : cmaj) kd.addNote(n, 0.5f);
    kd.best(root, minor, conf);
    CHECK(root == 0); CHECK(!minor); CHECK(conf > 0.6f);
}

void measurePerformance() {
    const double sr = 48000;
    // Latency: tone start -> note-on.
    {
        const double pre = 0.2;
        auto x = testsig::silence(sr, pre);
        testsig::append(x, testsig::voice(sr, 220.0, 0.5));
        NoteSettings ns;
        auto ons = onsOf(runNotes(x, sr, ns, 128));
        CHECK(ons.size() == 1);
        if (!ons.empty()) {
            const double ms = (ons[0].t - pre * sr) * 1000.0 / sr;
            std::printf("  latency tone->note-on @48k (minNoteMs=%.0f, block 128): %.1f ms\n", ns.minNoteMs, ms);
            CHECK(ms > 0 && ms < 120);
        }
        ns.minNoteMs = 0;
        ons = onsOf(runNotes(x, sr, ns, 128));
        if (!ons.empty())
            std::printf("  latency tone->note-on @48k (minNoteMs=0): %.1f ms\n", (ons[0].t - pre * sr) * 1000.0 / sr);
        PitchTracker pt; pt.prepare(sr, 128);
        std::printf("  PitchTracker window (latencySamples) @48k: %d (%.1f ms)\n", pt.latencySamples(), pt.latencySamples() * 1000.0 / sr);
    }
    // CPU: 20 s of vibrato voice with noise, 256-sample blocks.
    {
        const double secs = 20.0;
        auto x = testsig::voice(sr, 196.0, secs, 0.3, 40.0);
        testsig::addNoise(x, 0.003);
        PitchTracker pt; pt.prepare(sr, 256);
        NoteTracker nt; nt.prepare(sr); nt.settings.bend = BendMode::Assisted; nt.settings.scale = Scale::Major;
        std::vector<PitchTracker::Estimate> est; est.reserve(64);
        MidiOut out; out.reserve(1024);
        const auto t0 = std::chrono::steady_clock::now();
        for (size_t pos = 0; pos + 256 <= x.size(); pos += 256) {
            est.clear(); out.clear();
            pt.process(x.data() + pos, 256, est);
            nt.process(est, out);
        }
        const double el = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::printf("  CPU PitchTracker+NoteTracker @48k: %.2f ms per second of audio (%.3f%% of one core)\n",
                    el / secs * 1000.0, el / secs * 100.0);
    }
}

} // namespace

int main() {
    testScales();
    testYinAccuracy();
    testUnvoiced();
    testSteadyNote();
    testSequence();
    testVibrato();
    testKeyLock();
    testBends();
    testChordTracker();
    testChords();
    testKeyDetector();
    measurePerformance();
    TEST_MAIN_END();
}
