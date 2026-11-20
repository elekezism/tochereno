// Tests for Scales, PitchTracker (YIN), NoteTracker, Chords and KeyDetector.
#include "TestUtil.h"
#include "vox/Chords.h"
#include "vox/NoteTracker.h"
#include "vox/PitchTracker.h"
#include "vox/Scales.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <new>
#include <cstdio>
#include <initializer_list>
#include <string>

using namespace vox;

// Global allocation counter (checks that range changes and process() do not allocate).
static std::atomic<long> g_allocs{0};
void* operator new(std::size_t n) { ++g_allocs; if (void* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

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
    CHECK(kNumBuiltinScales == 15);
    CHECK(int(Scale::Count) == 16 && int(Scale::Custom) == 15);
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
    ChordSettings cl = cs; cl.voicing = Voicing::Cluster;
    CHECK(chordFor(60, 0, Scale::Major, cl) == (std::vector<int>{60, 62, 64, 67}));
    ChordSettings spread = cs; spread.voicing = Voicing::Spread;
    CHECK(chordFor(60, 0, Scale::Major, spread) == (std::vector<int>{60, 79, 88, 96}));
    // Clamping, dedupe, always contains the note
    CHECK(chordFor(126, 0, Scale::Chromatic, cs) == (std::vector<int>{118, 121, 126}));
    ChordSettings pw = cs; pw.degree[0] = ChordQuality::Power; pw.inversion = 2;
    auto p = chordFor(60, 0, Scale::Major, pw);
    CHECK(std::find(p.begin(), p.end(), 60) != p.end());
    for (size_t i = 1; i < p.size(); ++i) CHECK(p[i] > p[i - 1]);
    for (int n = 0; n < 128; ++n) for (int s = 0; s < int(Scale::Count); ++s) for (int v = 0; v < int(Voicing::Count); ++v)
        for (int q = 0; q < int(ChordQuality::Count); ++q) {
        ChordSettings all = cs; all.voicing = Voicing(v); all.includeRootBass = true; all.inversion = 3;
        all.degree[0] = all.degree[1] = all.degree[2] = all.degree[3] = all.degree[4] = all.degree[5] = all.degree[6] = ChordQuality(q);
        auto c = chordFor(n, 5, Scale(s), all);
        // Notes near the top of the MIDI range are octave-folded and may collide; the sung note stays.
        CHECK(std::find(c.begin(), c.end(), n) != c.end());
        for (int x : c) CHECK(x >= 0 && x <= 127);
        for (size_t i = 1; i < c.size(); ++i) CHECK(c[i] > c[i - 1]);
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


std::vector<int> ons1(const std::vector<TimedEvent>& ev, int channel) {   // note-ons on a channel (1-based)
    std::vector<int> r;
    for (auto& e : ev) if (isOn(e.ev) && (e.ev.status & 0x0F) == channel - 1) r.push_back(e.ev.data1);
    std::sort(r.begin(), r.end());
    return r;
}

void testCustomScales() {
    CHECK(std::string(scaleName(Scale::PhrygianDominant)) == "Phrygian Dominant");
    CHECK(scaleSteps(Scale::PhrygianDominant) == (std::vector<int>{0, 1, 4, 5, 7, 8, 10}));
    CHECK(std::string(scaleName(Scale::Custom)) == "Custom");
    CHECK(scaleMask(Scale::Major, 0) == 0x0AB5);
    CHECK(scaleMask(Scale::Major, 2) == ((1 << 2) | (1 << 4) | (1 << 6) | (1 << 7) | (1 << 9) | (1 << 11) | (1 << 1)));
    CHECK(scaleMask(Scale::Chromatic, 5) == kChromaticMask);
    for (int s = 0; s < kNumBuiltinScales; ++s) for (int r = 0; r < 12; ++r)
        for (int n = 40; n < 64; ++n) CHECK(inScale(n, r, Scale(s)) == inScale(n, scaleMask(Scale(s), r)));
    CHECK(maskSize(0x0AB5) == 7 && maskDistance(0x0AB5, 0x0AB5 | (1 << 6)) == 1);
    CHECK(effectiveMask(Scale::Custom, 3, 0) == kChromaticMask);
    CHECK(effectiveMask(Scale::Custom, 3, 0x91) == 0x91);
    CHECK(effectiveMask(Scale::Major, 0, 0x91) == 0x0AB5);

    // Custom set {C, E, G}
    const uint16_t ceg = (1 << 0) | (1 << 4) | (1 << 7);
    CHECK(inScale(64, ceg) && inScale(55, ceg) && !inScale(62, ceg));
    CHECK(snapToScale(61.9f, ceg) == 60);
    CHECK(snapToScale(62.0f, ceg) == 64);          // tie -> upwards
    CHECK(snapToScale(62.0f, ceg, 60) == 60);      // tie -> towards prev
    CHECK(snapToScale(65.4f, ceg) == 64);
    CHECK(snapToScale(66.0f, ceg) == 67);
    CHECK(snapToScale(70.0f, uint16_t(1 << 0)) == 72);   // single pitch class: always reachable
    CHECK(snapToScale(61.2f, uint16_t(0)) == 61);        // empty = chromatic
    CHECK(snapToScale(66.4f, scaleMask(Scale::Major, 0)) == snapToScale(66.4f, 0, Scale::Major));

    // closestScale
    int root = -1, d = -1;
    CHECK(closestScale(0x0AB5, root, -1, &d) == int(Scale::Major) && root == 0 && d == 0);
    CHECK(closestScale(0x0AB5, root, 9, &d) == int(Scale::NaturalMinor) && root == 9 && d == 0);
    CHECK(closestScale(0x0AB5, root, 2, &d) == int(Scale::Dorian) && root == 2);
    CHECK(closestScale(scaleMask(Scale::HarmonicMinor, 9), root) == int(Scale::HarmonicMinor) && root == 9);
    CHECK(closestScale(scaleMask(Scale::PhrygianDominant, 4), root, 4) == int(Scale::PhrygianDominant) && root == 4);
    const int sc = closestScale(uint16_t(0x0AB5 | (1 << 6)), root, -1, &d);    // C major + F#
    CHECK(d == 1 && scaleSteps(Scale(sc)).size() == 7);
    const uint16_t pent = scaleMask(Scale::MajorPentatonic, 0);
    CHECK(closestScale(pent, root, -1, &d) == int(Scale::MajorPentatonic) && root == 0 && d == 0);
    CHECK(closestScale(pent, root, 9, &d) == int(Scale::MinorPentatonic) && root == 9);
    CHECK(closestScale(ceg, root, -1, &d) >= 0 && d > 0);
    CHECK(closestScale(0, root) == int(Scale::Chromatic) && root == 0);
    CHECK(closestScale(kChromaticMask, root, -1, &d) == int(Scale::Chromatic) && d == 0);

    // Chords availability (F29)
    Scale ms; int mr;
    CHECK(matchBuiltinScale(0x0AB5, 9, ms, mr) && ms == Scale::NaturalMinor && mr == 9);
    CHECK(!matchBuiltinScale(ceg, 0, ms, mr));
    CHECK(chordsAvailable(Scale::Major, ceg));
    CHECK(chordsAvailable(Scale::Custom, 0x0AB5));
    CHECK(chordsAvailable(Scale::Custom, pent));
    CHECK(!chordsAvailable(Scale::Custom, ceg));
    CHECK(!chordsAvailable(Scale::Custom, uint16_t(0x0AB5 | (1 << 6))));

    // NoteTracker snapping to a custom mask, and chord availability on the tracker.
    const double sr = 48000;
    NoteSettings ns; ns.scale = Scale::Custom; ns.customMask = ceg;
    auto ons = onsOf(runNotes(testsig::voice(sr, midiToHz(62.3f), 0.4), sr, ns));
    CHECK(ons.size() == 1);
    if (!ons.empty()) CHECK(ons[0].ev.data1 == 64);
    ons = onsOf(runNotes(testsig::voice(sr, midiToHz(61.0f), 0.4), sr, ns));
    CHECK(ons.size() == 1);
    if (!ons.empty()) CHECK(ons[0].ev.data1 == 60);
    {
        NoteTracker nt; nt.settings = ns;
        CHECK(!nt.chordsAvailable());
        CHECK(nt.activeMask() == ceg);
        nt.settings.customMask = 0x0AB5;
        CHECK(nt.chordsAvailable());
        nt.forceChromatic = true;
        CHECK(nt.activeMask() == kChromaticMask);
    }
    // chords on + unmatched custom set -> melody note only
    ns.chordsOn = true;
    CHECK(onsOf(runNotes(testsig::voice(sr, midiToHz(60), 0.4), sr, ns)).size() == 1);
    // chords on + custom set matching D dorian (white keys, root D) -> D F A
    ns.customMask = 0x0AB5; ns.root = 2;
    auto ev = runNotes(testsig::voice(sr, midiToHz(62), 0.4), sr, ns);
    CHECK(ons1(ev, 1) == (std::vector<int>{62, 65, 69}));
}

void testCollector() {
    NoteCollector c;
    CHECK(!c.isActive() && c.mask() == 0);
    c.start();
    CHECK(c.isActive() && c.active);
    // A minor pentatonic melody (A C D E G) + a 30 ms F# glitch (below the 80 ms threshold).
    const int notes[] = {57, 60, 62, 64, 67, 66, 69, 64, 57};
    const float secs[] = {0.3f, 0.3f, 0.2f, 0.25f, 0.2f, 0.03f, 0.2f, 0.15f, 0.4f};
    for (size_t i = 0; i < 9; ++i) c.addNote(notes[i], secs[i]);
    const uint16_t pentA = (1 << 9) | (1 << 0) | (1 << 2) | (1 << 4) | (1 << 7);
    CHECK(c.mask() == pentA);
    CHECK_NEAR(c.seconds(9), 0.9, 1e-4);
    CHECK(c.suggestedRoot() == 9);
    CHECK(c.suggestedScale() == Scale::MinorPentatonic);
    // Add B and F -> the white keys, A has the most time -> A natural minor.
    c.addNote(71, 0.2f); c.addNote(65, 0.1f);
    CHECK(c.mask() == 0x0AB5);
    CHECK(c.suggestedRoot() == 9 && c.suggestedScale() == Scale::NaturalMinor);
    int r; Scale s; int d;
    c.suggestion(r, s, d);
    CHECK(d == 0);
    c.stop();
    CHECK(!c.isActive());
    c.start();
    CHECK(c.mask() == 0);
    // Same notes, C-centred -> C major.
    for (int n : {60, 64, 67, 60, 62, 65, 69, 71}) c.addNote(n, 0.15f);
    CHECK(c.suggestedRoot() == 0 && c.suggestedScale() == Scale::Major);
}

void testKeyRanking() {
    KeyDetector kd;
    KeyCandidate top[120];
    auto feed = [&](std::initializer_list<int> notes, std::initializer_list<float> d) {
        kd.reset();
        auto di = d.begin();
        for (int n : notes) { kd.addNote(n, *di); if (di + 1 != d.end()) ++di; }
    };
    auto check = [&](int root, Scale sc, const char* what) {
        const int n = kd.rank(top, 120);
        CHECK(n == 120);
        for (int i = 1; i < n; ++i) CHECK(top[i].score <= top[i - 1].score + 0.0201f);
        if (top[0].root != root || top[0].scale != sc)
            std::printf("  key %s: got %d %s (%.3f)\n", what, top[0].root, scaleName(top[0].scale), top[0].score);
        CHECK(top[0].root == root && top[0].scale == sc);
        for (int i = 0; i < n; ++i) CHECK(KeyDetector::isCandidate(top[i].scale));
    };
    // D dorian: D-centred, white keys (B natural)
    feed({62, 64, 65, 67, 69, 71, 72, 74, 69, 62, 65, 62}, {1.0f, 0.3f, 0.4f, 0.3f, 0.6f, 0.3f, 0.3f, 0.8f, 0.5f, 0.8f, 0.3f, 1.0f});
    check(2, Scale::Dorian, "D dorian");
    // G mixolydian
    feed({67, 69, 71, 72, 74, 76, 77, 79, 74, 67, 71, 67}, {1.0f, 0.3f, 0.4f, 0.3f, 0.6f, 0.3f, 0.4f, 0.8f, 0.5f, 0.8f, 0.3f, 1.0f});
    check(7, Scale::Mixolydian, "G mixolydian");
    // A harmonic minor (G#)
    feed({69, 71, 72, 74, 76, 77, 80, 81, 76, 69, 72, 69}, {1.0f, 0.3f, 0.4f, 0.3f, 0.6f, 0.3f, 0.4f, 0.8f, 0.5f, 0.8f, 0.3f, 1.0f});
    check(9, Scale::HarmonicMinor, "A harmonic minor");
    // E phrygian dominant (same notes, E-centred)
    feed({64, 65, 68, 69, 71, 72, 74, 76, 71, 64, 68, 64}, {1.0f, 0.4f, 0.4f, 0.3f, 0.6f, 0.3f, 0.3f, 0.8f, 0.5f, 0.8f, 0.4f, 1.0f});
    check(4, Scale::PhrygianDominant, "E phrygian dominant");
    // E major
    feed({64, 66, 68, 69, 71, 73, 75, 76, 71, 64, 68, 64}, {1.0f, 0.3f, 0.4f, 0.3f, 0.6f, 0.3f, 0.3f, 0.8f, 0.5f, 0.8f, 0.3f, 1.0f});
    check(4, Scale::Major, "E major");
    int r; Scale s; float conf;
    kd.bestScale(r, s, conf);
    CHECK(r == 4 && s == Scale::Major && conf > 0.6f);
    CHECK(kd.distinctNotes() == 7);
    CHECK(kd.distinctNotes(2.0f) == 1);   // only E has >= 2 s
    CHECK(!KeyDetector::isCandidate(Scale::Chromatic) && !KeyDetector::isCandidate(Scale::Custom)
          && !KeyDetector::isCandidate(Scale::Blues) && KeyDetector::isCandidate(Scale::PhrygianDominant));
}

void testBendTargets() {
    const double sr = 48000;
    auto x = testsig::voice(sr, 440.0 * std::pow(2.0, 40.0 / 1200.0), 0.6);   // A4 + 40 cents
    NoteSettings ns; ns.scale = Scale::Major; ns.bend = BendMode::Exact; ns.chordsOn = true; ns.chords.channel = 2;
    auto bendChannels = [&](const NoteSettings& cfg) {
        int mask = 0;
        for (auto& e : runNotes(x, sr, cfg)) if (isBend(e.ev) && bendValue(e.ev) != 8192) mask |= 1 << (e.ev.status & 0x0F);
        return mask;
    };
    ns.bendTarget = BendTarget::Melody; CHECK(bendChannels(ns) == 1);
    ns.bendTarget = BendTarget::Chords; CHECK(bendChannels(ns) == 2);
    ns.bendTarget = BendTarget::Both;   CHECK(bendChannels(ns) == 3);
    // Chords off or on a shared channel: bend on the melody channel whatever the target.
    NoteSettings off = ns; off.chordsOn = false; off.bendTarget = BendTarget::Chords;
    CHECK(bendChannels(off) == 1);
    NoteSettings shared = ns; shared.chords.channel = 0; shared.bendTarget = BendTarget::Chords;
    CHECK(bendChannels(shared) == 1);
    NoteSettings none = ns; none.bend = BendMode::Off;
    CHECK(bendChannels(none) == 0);
    // Bends on both channels are reset to centre on the next note.
    std::vector<float> y = x;
    testsig::append(y, testsig::voice(sr, midiToHz(72), 0.4));
    ns.bendTarget = BendTarget::Both;
    auto ev = runNotes(y, sr, ns);
    int lastB[2] = {-1, -1};
    for (auto& e : ev) {
        if (isBend(e.ev)) lastB[e.ev.status & 1] = bendValue(e.ev);
        if (isOn(e.ev) && e.ev.data1 == 72 && (e.ev.status & 0x0F) == 0) break;   // melody C5
    }
    CHECK(lastB[0] == 8192 && lastB[1] == 8192);
}

void testChordChannels() {
    const double sr = 48000;
    std::vector<float> x = testsig::voice(sr, midiToHz(69), 0.4);
    testsig::append(x, testsig::silence(sr, 0.2));
    NoteSettings ns; ns.scale = Scale::Major; ns.chordsOn = true;
    // shared channel: chord only
    auto ev = runNotes(x, sr, ns);
    CHECK(ons1(ev, 1) == (std::vector<int>{69, 72, 76}));
    CHECK(countOffs(ev) == 3);
    // separate chord channel: melody note on ch 1, chord on ch 5
    ns.chords.channel = 5;
    ev = runNotes(x, sr, ns);
    CHECK(ons1(ev, 1) == (std::vector<int>{69}));
    CHECK(ons1(ev, 5) == (std::vector<int>{69, 72, 76}));
    CHECK(countOffs(ev) == 4);
    int offCh5 = 0;
    for (auto& e : ev) if (isOff(e.ev) && (e.ev.status & 0x0F) == 4) ++offCh5;
    CHECK(offCh5 == 3);
    // melody note muted
    ns.chords.playMelodyNote = false;
    ev = runNotes(x, sr, ns);
    CHECK(ons1(ev, 1).empty());
    CHECK(ons1(ev, 5) == (std::vector<int>{69, 72, 76}));
    // follow off: chord root fixed in octave 3 (C4 = 60 -> A3 = 57), melody stays where sung
    ns.chords.playMelodyNote = true; ns.chords.follow = false; ns.chords.octave = 3;
    ev = runNotes(x, sr, ns);
    CHECK(ons1(ev, 1) == (std::vector<int>{69}));
    CHECK(ons1(ev, 5) == (std::vector<int>{57, 60, 64}));
    // allNotesOff releases both channels
    {
        PitchTracker pt; pt.prepare(sr, 256);
        NoteTracker nt; nt.prepare(sr); nt.settings = ns;
        std::vector<PitchTracker::Estimate> est; MidiOut out;
        pt.process(x.data(), int(sr * 0.3), est);
        nt.process(est, out);
        out.clear();
        nt.allNotesOff(out, 0);
        CHECK(out.size() == 4);
        CHECK(nt.currentNote() == -1);
    }
}

void testChordPresets() {
    ChordSettings cs;
    // Triads
    applyChordPreset(cs, ChordPreset::Triads, Scale::Major);
    for (auto q : cs.degree) CHECK(q == ChordQuality::Auto);
    CHECK(chordFor(65, 0, Scale::Major, cs) == (std::vector<int>{65, 69, 72}));
    // Sevenths
    applyChordPreset(cs, ChordPreset::Sevenths, Scale::Major);
    CHECK(chordFor(60, 0, Scale::Major, cs) == (std::vector<int>{60, 64, 67, 71}));
    CHECK(chordFor(62, 0, Scale::Major, cs) == (std::vector<int>{62, 65, 69, 72}));
    CHECK(chordFor(67, 0, Scale::Major, cs) == (std::vector<int>{67, 71, 74, 77}));
    CHECK(chordFor(71, 0, Scale::Major, cs) == (std::vector<int>{71, 74, 77, 81}));
    CHECK(chordFor(69, 9, Scale::NaturalMinor, cs) == (std::vector<int>{69, 72, 76, 79}));
    CHECK(chordFor(60, 0, Scale::Chromatic, cs) == (std::vector<int>{60, 64, 67, 70}));
    // Pop Basic in C: I ii7 iii IVadd9 V vi7 vii°
    applyChordPreset(cs, ChordPreset::PopBasic, Scale::Major);
    CHECK(chordFor(60, 0, Scale::Major, cs) == (std::vector<int>{60, 64, 67}));
    CHECK(chordFor(62, 0, Scale::Major, cs) == (std::vector<int>{62, 65, 69, 72}));
    CHECK(chordFor(64, 0, Scale::Major, cs) == (std::vector<int>{64, 67, 71}));
    CHECK(chordFor(65, 0, Scale::Major, cs) == (std::vector<int>{65, 69, 72, 79}));
    CHECK(chordFor(67, 0, Scale::Major, cs) == (std::vector<int>{67, 71, 74}));
    CHECK(chordFor(69, 0, Scale::Major, cs) == (std::vector<int>{69, 72, 76, 79}));
    CHECK(chordFor(71, 0, Scale::Major, cs) == (std::vector<int>{71, 74, 77}));
    // Pop Advanced in C: Iadd9 ii9 iii7 IVmaj7 Vsus4 vi7 viiø7
    applyChordPreset(cs, ChordPreset::PopAdvanced, Scale::Major);
    CHECK(chordFor(60, 0, Scale::Major, cs) == (std::vector<int>{60, 64, 67, 74}));
    CHECK(chordFor(62, 0, Scale::Major, cs) == (std::vector<int>{62, 65, 69, 72, 76}));
    CHECK(chordFor(64, 0, Scale::Major, cs) == (std::vector<int>{64, 67, 71, 74}));
    CHECK(chordFor(65, 0, Scale::Major, cs) == (std::vector<int>{65, 69, 72, 76}));
    CHECK(chordFor(67, 0, Scale::Major, cs) == (std::vector<int>{67, 72, 74}));
    CHECK(chordFor(69, 0, Scale::Major, cs) == (std::vector<int>{69, 72, 76, 79}));
    CHECK(chordFor(71, 0, Scale::Major, cs) == (std::vector<int>{71, 74, 77, 81}));
    // Every preset chord is diatonic, in C major and in A minor (and transposed to E major).
    for (int p = 0; p < int(ChordPreset::Custom); ++p) {
        for (Scale sc : {Scale::Major, Scale::NaturalMinor}) for (int root : {0, 9, 4}) {
            ChordSettings t; applyChordPreset(t, ChordPreset(p), sc);
            for (int st : scaleSteps(sc)) {
                const int note = 60 + ((root + st) % 12);
                for (int n : chordFor(note, root, sc, t)) CHECK(inScale(n, root, sc));
            }
        }
    }
    // Custom keeps the table; other scales fall back to diatonic triads / sevenths.
    ChordSettings keep; keep.degree[2] = ChordQuality::Power;
    applyChordPreset(keep, ChordPreset::Custom, Scale::Major);
    CHECK(keep.degree[2] == ChordQuality::Power && keep.degree[0] == ChordQuality::Auto);
    applyChordPreset(keep, ChordPreset::PopAdvanced, Scale::Dorian);
    for (auto q : keep.degree) CHECK(q == ChordQuality::Auto7);
    applyChordPreset(keep, ChordPreset::PopBasic, Scale::Lydian);
    for (auto q : keep.degree) CHECK(q == ChordQuality::Auto);
    CHECK(std::string(chordPresetName(ChordPreset::PopAdvanced)) == "Pop Advanced");
    CHECK(std::string(chordQualityName(ChordQuality::HalfDim7)) == "HalfDim7");
    for (int q = 0; q < int(ChordQuality::Count); ++q) CHECK(std::string(chordQualityName(ChordQuality(q))) != "?");
    CHECK(int(ChordQuality::Power) == 10 && int(ChordQuality::Auto7) == 11);   // stable order
}

void testVoicings() {
    ChordSettings cs;
    CHECK(std::string(voicingName(Voicing::Block)) == "Block" && Voicing::Close == Voicing::Block);
    CHECK(std::string(voicingName(Voicing::Cluster)) == "Cluster" && std::string(voicingName(Voicing::Spread)) == "Spread");
    // Block (close)
    CHECK(chordFor(60, 0, Scale::Major, cs) == (std::vector<int>{60, 64, 67}));
    // Cluster: narrowest span incl. the diatonic 2nd, chord root in place
    cs.voicing = Voicing::Cluster;
    CHECK(chordFor(60, 0, Scale::Major, cs) == (std::vector<int>{60, 62, 64, 67}));
    CHECK(chordFor(69, 0, Scale::Major, cs) == (std::vector<int>{69, 71, 72, 76}));
    ChordSettings g7 = cs; g7.degree[4] = ChordQuality::Dom7;
    auto c = chordFor(67, 0, Scale::Major, g7);
    CHECK(c == (std::vector<int>{62, 65, 67, 69, 71}));
    CHECK(c.back() - c.front() <= 9);
    cs.inversion = 2;   // ignored for Cluster
    CHECK(chordFor(60, 0, Scale::Major, cs) == (std::vector<int>{60, 62, 64, 67}));
    // Spread: four octave ranges; with root bass five
    cs = ChordSettings(); cs.voicing = Voicing::Spread;
    c = chordFor(60, 0, Scale::Major, cs);
    CHECK(c == (std::vector<int>{60, 79, 88, 96}));
    auto ranges = [](const std::vector<int>& v) { std::vector<int> o; for (int n : v) if (std::find(o.begin(), o.end(), n / 12) == o.end()) o.push_back(n / 12); return int(o.size()); };
    CHECK(ranges(c) == 4);
    ChordSettings sb = cs; sb.includeRootBass = true;
    c = chordFor(60, 0, Scale::Major, sb);
    CHECK(c == (std::vector<int>{48, 60, 79, 88, 96}));
    CHECK(ranges(c) == 5);
    ChordSettings s7 = cs; s7.degree[4] = ChordQuality::Dom7;
    CHECK(chordFor(43, 0, Scale::Major, s7) == (std::vector<int>{43, 62, 71, 89}));
    // Follow / Shift
    ChordSettings f; f.follow = false; f.octave = 3;
    CHECK(chordFor(72, 0, Scale::Major, f) == (std::vector<int>{48, 52, 55}));
    CHECK(chordFor(48, 0, Scale::Major, f) == (std::vector<int>{48, 52, 55}));
    f.octave = 4;
    CHECK(chordFor(84, 0, Scale::Major, f) == (std::vector<int>{60, 64, 67}));
    f.octave = 2;
    CHECK(chordFor(64, 0, Scale::Major, f) == (std::vector<int>{40, 43, 47}));
    f.follow = true;
    CHECK(chordFor(64, 0, Scale::Major, f) == (std::vector<int>{64, 67, 71}));
}

void testStickiness() {
    CHECK_NEAR(stickinessToHysteresisCents(0.0f), 10, 1e-4);
    CHECK_NEAR(stickinessToHysteresisCents(0.5f), 40, 1e-4);
    CHECK_NEAR(stickinessToHysteresisCents(1.0f), 90, 1e-4);
    CHECK_NEAR(stickinessToMinNoteMs(0.0f), 15, 1e-4);
    CHECK_NEAR(stickinessToMinNoteMs(0.5f), 35, 1e-4);
    CHECK_NEAR(stickinessToMinNoteMs(1.0f), 80, 1e-4);
    NoteSettings def;
    CHECK(def.stickiness < 0);
    CHECK_NEAR(stickinessToHysteresisCents(0.5f), def.hysteresisCents, 1e-4);
    CHECK_NEAR(stickinessToMinNoteMs(0.5f), def.minNoteMs, 1e-4);
    const double sr = 48000;
    // C4 then C4 + 60 cents: low stickiness switches to C#4, default and high stickiness hold C4.
    std::vector<float> x = testsig::voice(sr, midiToHz(60.0f), 0.3);
    testsig::append(x, testsig::voice(sr, midiToHz(60.6f), 0.4));
    NoteSettings ns; ns.keyLock = false;
    CHECK(onsOf(runNotes(x, sr, ns)).size() == 1);
    ns.stickiness = 0.0f; CHECK(onsOf(runNotes(x, sr, ns)).size() == 2);
    ns.stickiness = 1.0f; CHECK(onsOf(runNotes(x, sr, ns)).size() == 1);
    // stickiness 0.5 == defaults on a vibrato sequence
    std::vector<float> y = testsig::voice(sr, 220.0, 0.5, 0.3, 35.0);
    testsig::append(y, testsig::voice(sr, 247.0, 0.5, 0.3, 35.0));
    NoteSettings a; NoteSettings b; b.stickiness = 0.5f;
    auto ea = runNotes(y, sr, a), eb = runNotes(y, sr, b);
    CHECK(ea.size() == eb.size());
    for (size_t i = 0; i < std::min(ea.size(), eb.size()); ++i) CHECK(ea[i].t == eb[i].t && ea[i].ev.data1 == eb[i].ev.data1);

    // Assisted bend anchor follows stickiness (F22): dead zone 0.10 / 0.30 / 0.55 semitones at 0 / 0.5 / 1.
    CHECK_NEAR(stickinessToAssistDeadZone(0.0f), 0.10, 1e-5);
    CHECK_NEAR(stickinessToAssistDeadZone(0.5f), 0.30, 1e-5);
    CHECK_NEAR(stickinessToAssistDeadZone(1.0f), 0.55, 1e-5);
    {
        auto z = testsig::voice(sr, 440.0 * std::pow(2.0, 25.0 / 1200.0), 0.8);
        NoteSettings as; as.keyLock = false; as.bend = BendMode::Assisted;
        auto bendFor = [&](float st) { NoteSettings q = as; q.stickiness = st; return std::abs(lastBend(runNotes(z, sr, q)) - 8192); };
        const int bDef = bendFor(-1.0f), b0 = bendFor(0.0f), bMid = bendFor(0.5f), b1 = bendFor(1.0f);
        std::printf("  assisted bend at +25 cents: stickiness 0 -> %d, 0.5 -> %d, 1 -> %d, unset -> %d (exact %d)\n", b0, bMid, b1, bDef,
                    int(std::lround(0.25 / 2.0 * 8192)));
        CHECK(bMid == bDef);           // 0.5 reproduces the fixed dead zone
        CHECK(b0 > bMid + 200);        // low stickiness: weak anchor, bend passes
        CHECK(b1 < bMid - 100);        // high stickiness: strong anchor
    }
}

void testFastOnsetStability() {
    const double sr = 48000;
    // A 20 ms blip of another pitch inside a held note does not trigger a change (minNoteMs applies)...
    std::vector<float> x = testsig::voice(sr, midiToHz(60), 0.3);
    testsig::append(x, testsig::voice(sr, midiToHz(64), 0.02));
    testsig::append(x, testsig::voice(sr, midiToHz(60), 0.3));
    NoteSettings ns; ns.keyLock = false;
    CHECK(onsOf(runNotes(x, sr, ns)).size() == 1);
    // Short gaps between notes, with various noise floors: no false notes at onsets/offsets (the
    // incremental YIN must not leave residue from a loud note that fakes a pitch in quiet input).
    for (double noise : {0.0, 3e-5, 3e-4, 3e-3}) {
        std::vector<float> y = testsig::silence(sr, 0.1);
        for (int m : {64, 66, 68, 57, 76, 45}) { testsig::append(y, testsig::voice(sr, midiToHz(float(m)), 0.3)); testsig::append(y, testsig::silence(sr, 0.05)); }
        if (noise > 0) testsig::addNoise(y, noise, 11);
        auto ons = onsOf(runNotes(y, sr, ns, 128));
        std::vector<int> got;
        for (auto& e : ons) got.push_back(e.ev.data1);
        if (got != (std::vector<int>{64, 66, 68, 57, 76, 45})) {
            std::printf("  noise %g:", noise); for (int g : got) std::printf(" %d", g); std::printf("\n");
        }
        CHECK(got == (std::vector<int>{64, 66, 68, 57, 76, 45}));
    }
    // ...and noisy, quiet or vibrato onsets still give exactly one correct note.
    for (unsigned seed = 1; seed <= 5; ++seed) {
        auto y = testsig::silence(sr, 0.1);
        testsig::append(y, testsig::voice(sr, midiToHz(55 + float(seed)), 0.4, 0.05 + 0.05 * seed, 25.0));
        testsig::addNoise(y, 0.004, seed);
        testsig::append(y, testsig::silence(sr, 0.2));
        auto ons = onsOf(runNotes(y, sr, ns, 64 * int(seed)));
        CHECK(ons.size() == 1);
        if (!ons.empty()) CHECK(ons[0].ev.data1 == 55 + int(seed));
    }
}

// Voice-like tone whose pitch follows a MIDI-pitch function of time (smoothstep glides etc.).
template <class F>
std::vector<float> voicePath(double sr, double seconds, F midiAt, double amp = 0.3) {
    std::vector<float> y(size_t(sr * seconds));
    double ph = 0;
    for (size_t i = 0; i < y.size(); ++i) {
        ph += 2 * testsig::kPi * double(midiToHz(float(midiAt(double(i) / sr)))) / sr;
        double v = 0;
        for (int h = 1; h <= 8; ++h) v += std::sin(h * ph) / (h * 1.3);
        y[i] = float(amp * v * 0.6);
    }
    return y;
}
double smooth01(double u) { u = std::clamp(u, 0.0, 1.0); return u * u * (3 - 2 * u); }

void testNoteTimingRound4() {
    const double sr = 48000;
    NoteSettings ns; ns.scale = Scale::Major; ns.root = 0;
    const double lat = 1602.0 / sr;   // PitchTracker window (Full range) for delay compensation
    // Scoop: onset 65 cents flat of C4 (59.35 snaps to B), rising to C4 over 80 ms -> C4 only, no B first.
    {
        auto x = testsig::silence(sr, 0.1);
        testsig::append(x, voicePath(sr, 0.5, [](double t) { return 59.35 + 0.65 * smooth01(t / 0.08); }));
        auto ons = onsOf(runNotes(x, sr, ns, 128));
        CHECK(ons.size() == 1);
        if (!ons.empty()) { CHECK(ons[0].ev.data1 == 60); CHECK(double(ons[0].t) / sr - lat - 0.1 < 0.040); }
        NoteSettings off = ns; off.scoopBiasCents = 0;   // old behaviour: B first, then C
        auto o2 = onsOf(runNotes(x, sr, off, 128));
        CHECK(o2.size() == 2 && o2[0].ev.data1 == 59);
    }
    // A genuinely sharp B (30 cents sharp, steady) is still B, without a flash of C first.
    {
        auto x = testsig::silence(sr, 0.1);
        testsig::append(x, testsig::voice(sr, midiToHz(59.3f), 0.5));
        auto ons = onsOf(runNotes(x, sr, ns, 128));
        CHECK(ons.size() == 1 && ons[0].ev.data1 == 59);
        if (!ons.empty()) CHECK(double(ons[0].t) / sr - lat - 0.1 < 0.035);
    }
    // Legato glide C4 -> E4 over 100 ms starting at 0.4 s (midpoint 0.45 s): E4 follows within 35 ms of the
    // midpoint with glide commit (and without passing through D4), later without it.
    {
        auto glide = [](double t) { return 60.0 + 4.0 * smooth01((t - 0.4) / 0.1); };
        auto x = testsig::silence(sr, 0.1);
        testsig::append(x, voicePath(sr, 1.0, glide));
        auto ons = onsOf(runNotes(x, sr, ns, 128));
        CHECK(ons.size() == 2);
        double tFast = 1e9, tSlow = 1e9;
        if (ons.size() == 2) { CHECK(ons[0].ev.data1 == 60 && ons[1].ev.data1 == 64); tFast = double(ons[1].t) / sr - lat - 0.55; }
        NoteSettings slow = ns; slow.glideDetect = false;
        auto o2 = onsOf(runNotes(x, sr, slow, 128));
        CHECK(o2.size() == 2);
        if (o2.size() == 2) tSlow = double(o2[1].t) / sr - lat - 0.55;
        std::printf("  legato glide C4->E4: change %.1f ms after the glide midpoint (glideDetect off: %.1f ms)\n", 1000 * tFast, 1000 * tSlow);
        CHECK(tFast < 0.035);
        CHECK(tFast < tSlow - 0.010);
    }
    // Glide commit is not fooled by vibrato (60 cents, 5.5 Hz) or an octave jump of the estimate.
    {
        auto x = testsig::silence(sr, 0.1);
        testsig::append(x, voicePath(sr, 1.2, [](double t) { return 64.0 + 0.6 * std::sin(2 * testsig::kPi * 5.5 * t); }));
        CHECK(onsOf(runNotes(x, sr, ns, 128)).size() == 1);
    }
}

void testVoiceRanges() {
    const double sr = 48000;
    PitchTracker pt; pt.prepare(sr, 256);
    CHECK(pt.voiceRange() == VoiceRange::Full);
    CHECK(pt.latencySamples() == 1602);
    std::printf("  voice range presets @48k:");
    int prev = 1 << 30;
    for (VoiceRange r : {VoiceRange::Bass, VoiceRange::Baritone, VoiceRange::Tenor, VoiceRange::Alto, VoiceRange::Soprano}) {
        pt.setVoiceRange(r);
        CHECK(pt.voiceRange() == r);
        CHECK(pt.latencySamples() == PitchTracker::latencySamplesFor(r, sr));
        CHECK(pt.latencySamples() < prev);   // higher ranges answer faster
        prev = pt.latencySamples();
        std::printf(" %s %.1f ms", voiceRangeName(r), 1000.0 * pt.latencySamples() / sr);
    }
    pt.setVoiceRange(VoiceRange::Instrument);
    std::printf(" Instrument %.1f ms\n", 1000.0 * pt.latencySamples() / sr);
    CHECK(pt.latencySamples() > 2048 && pt.latencySamples() <= 4096);
    pt.setVoiceRange(VoiceRange::Alto);
    CHECK(pt.latencySamples() * 1000.0 / sr >= 15.0 && pt.latencySamples() * 1000.0 / sr <= 20.0);
    pt.setVoiceRange(VoiceRange::Soprano);
    CHECK(pt.latencySamples() * 1000.0 / sr >= 12.0 && pt.latencySamples() * 1000.0 / sr <= 20.0);
    pt.setVoiceRange(VoiceRange::Full);
    CHECK(pt.latencySamples() == 1602);
    CHECK(PitchTracker::latencySamplesFor(VoiceRange::Full, 96000) == 2048);   // cap unchanged for Full

    // Range changes between blocks are allocation-free and the tracker keeps working.
    auto x = testsig::voice(sr, 330.0, 1.0);
    std::vector<PitchTracker::Estimate> est; est.reserve(256);
    std::vector<float> hz;
    hz.reserve(4096);
    const VoiceRange seq[] = {VoiceRange::Soprano, VoiceRange::Instrument, VoiceRange::Alto, VoiceRange::Full, VoiceRange::Tenor};
    const long before = g_allocs.load();
    for (size_t pos = 0, k = 0; pos + 256 <= x.size(); pos += 256, ++k) {
        if (k % 30 == 0) pt.setVoiceRange(seq[(k / 30) % 5]);
        est.clear();
        pt.process(x.data() + pos, 256, est);
        for (auto& e : est) if (e.hz > 0 && e.confidence > 0.8f) hz.push_back(e.hz);
    }
    CHECK(g_allocs.load() == before);
    int good = 0;
    for (float h : hz) good += std::fabs(centsErr(h, 330.0)) < 20.0;
    CHECK(!hz.empty() && good > int(hz.size() * 0.95));

    // Instrument range tracks a 41 Hz bass E1 the Full range cannot reach.
    auto lowE = testsig::voice(sr, 41.2, 1.0);
    PitchTracker inst; inst.setVoiceRange(VoiceRange::Instrument); inst.prepare(sr, 512);
    std::vector<PitchTracker::Estimate> all;
    for (size_t pos = 0; pos + 512 <= lowE.size(); pos += 512) inst.process(lowE.data() + pos, 512, all);
    int ok = 0, voiced = 0;
    for (size_t i = all.size() / 2; i < all.size(); ++i) if (all[i].hz > 0) { ++voiced; ok += std::fabs(centsErr(all[i].hz, 41.2)) < 25.0; }
    CHECK(voiced > 0 && ok > voiced * 9 / 10);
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
            std::printf("  latency tone->note-on @48k (defaults: onsetMs=%.0f minNoteMs=%.0f, block 128): %.1f ms\n", ns.onsetMs, ns.minNoteMs, ms);
            CHECK(ms > 0 && ms <= 35.0);
        }
        for (double r : {44100.0, 96000.0}) {
            auto y = testsig::silence(r, pre);
            testsig::append(y, testsig::voice(r, 220.0, 0.5));
            ons = onsOf(runNotes(y, r, NoteSettings(), 128));
            CHECK(ons.size() == 1);
            if (!ons.empty()) {
                const double ms = (ons[0].t - pre * r) * 1000.0 / r;
                std::printf("  latency tone->note-on @%gk (defaults): %.1f ms\n", r / 1000.0, ms);
                CHECK(ms > 0 && ms <= 35.0);
            }
        }
        for (double f : {82.0, 110.0, 440.0}) {
            auto y = testsig::silence(sr, pre);
            testsig::append(y, testsig::voice(sr, f, 0.5));
            ons = onsOf(runNotes(y, sr, NoteSettings(), 128));
            CHECK(ons.size() == 1);
            if (!ons.empty()) std::printf("  latency tone->note-on @48k, %g Hz: %.1f ms\n", f, (ons[0].t - pre * sr) * 1000.0 / sr);
        }
        ns.onsetMs = ns.minNoteMs = 35.0f;
        ons = onsOf(runNotes(x, sr, ns, 128));
        if (!ons.empty())
            std::printf("  latency tone->note-on @48k (old behaviour, onsetMs=minNoteMs=35): %.1f ms\n", (ons[0].t - pre * sr) * 1000.0 / sr);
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
    testCustomScales();
    testCollector();
    testKeyRanking();
    testBendTargets();
    testChordChannels();
    testChordPresets();
    testVoicings();
    testStickiness();
    testFastOnsetStability();
    testNoteTimingRound4();
    testVoiceRanges();
    measurePerformance();
    TEST_MAIN_END();
}
