// End-to-end: Engine with pitch + triggers + expression together, mixed block sizes.
#include "TestUtil.h"
#include "vox/Engine.h"
#include <algorithm>
#include <initializer_list>

using namespace vox;

static MidiOut runEngine(Engine& e, const std::vector<float>& x, unsigned seed = 7) {
    MidiOut all, blk;
    std::mt19937 g(seed);
    std::uniform_int_distribution<int> bs(32, 512);
    size_t pos = 0;
    while (pos < x.size()) {
        int n = std::min<int>(bs(g), int(x.size() - pos));
        blk.clear();
        e.process(x.data() + pos, n, blk);
        for (size_t i = 0; i < blk.size(); ++i) {
            CHECK(blk[i].sampleOffset >= 0 && blk[i].sampleOffset < n);
            if (i) CHECK(blk[i].sampleOffset >= blk[i - 1].sampleOffset);
            auto ev = blk[i]; ev.sampleOffset += int(pos); all.push_back(ev);
        }
        pos += size_t(n);
    }
    return all;
}


static std::vector<float> melody(double sr, std::initializer_list<int> notes, double secs, double gap = 0.05) {
    std::vector<float> x = testsig::silence(sr, 0.1);
    for (int m : notes) { testsig::append(x, testsig::voice(sr, midiToHz(float(m)), secs)); testsig::append(x, testsig::silence(sr, gap)); }
    return x;
}
static std::vector<int> noteOns(const MidiOut& ev, int channel = 1) {
    std::vector<int> r;
    for (auto& m : ev) if ((m.status & 0xF0) == 0x90 && m.data2 > 0 && (m.status & 0x0F) == channel - 1) r.push_back(m.data1);
    return r;
}

static void testEngineKeyFeatures() {
    const double sr = 48000;
    // --- real note durations reach the key detector (not a fixed 0.25 s per note)
    {
        Engine e; e.prepare(sr, 256);
        e.autoKey = true; e.autoKeyMinNotes = 100;   // never lock: just listen
        auto x = melody(sr, {64}, 0.8, 0.2);
        runEngine(e, x);
        CHECK(e.keyDetect.distinctNotes(0.7f) == 1);
        CHECK(e.keyDetect.distinctNotes(0.85f) == 0);
        CHECK(!e.keyLocked());
    }
    // --- auto key: listens chromatically, locks to E major after >= 6 notes, then snaps to it
    {
        Engine e; e.prepare(sr, 512);
        e.notes.settings.scale = Scale::Major; e.notes.settings.root = 0;   // C major before detection
        e.autoKey = true;
        auto x = melody(sr, {64, 66, 68}, 0.3);
        auto ev = runEngine(e, x);
        CHECK(noteOns(ev) == (std::vector<int>{64, 66, 68}));            // chromatic while listening
        CHECK(!e.keyLocked() && !e.uiKeyLocked.load());
        CHECK(e.uiKeyNotes.load() == 3);
        auto y = melody(sr, {69, 71, 73, 75, 76, 71, 68, 64, 64}, 0.3);
        runEngine(e, y, 9);
        CHECK(e.keyLocked());
        CHECK(e.notes.settings.root == 4 && e.notes.settings.scale == Scale::Major);
        CHECK(e.uiKeyRoot.load() == 4 && e.uiKeyScale.load() == int(Scale::Major));
        CHECK(e.uiKeyConfidence.load() >= e.autoKeyThreshold);
        std::printf("auto key: root %d %s conf %.2f after %d notes\n", e.uiKeyRoot.load(), scaleName(Scale(e.uiKeyScale.load())),
                    e.uiKeyConfidence.load(), e.uiKeyNotes.load());
        // locked: F natural (65) is snapped into E major (64 or 66)
        ev = runEngine(e, melody(sr, {65}, 0.3), 3);
        auto ons = noteOns(ev);
        CHECK(ons.size() == 1);
        if (!ons.empty()) CHECK(ons[0] == 64 || ons[0] == 66);
        // redetect: unlock, listen again (chromatic), new key G major-ish melody locks to G
        e.redetectKey();
        ev = runEngine(e, melody(sr, {67}, 0.3), 4);             // G natural is not in E major...
        CHECK(!e.keyLocked());
        CHECK(noteOns(ev) == (std::vector<int>{67}));            // ...but is kept: listening again
        runEngine(e, melody(sr, {67, 69, 71, 72, 74, 76, 78, 79, 74, 67, 67}, 0.3), 5);
        CHECK(e.keyLocked());
        if (e.notes.settings.root != 7) std::printf("relocked to %d %s\n", e.notes.settings.root, scaleName(e.notes.settings.scale));
        CHECK(e.notes.settings.root == 7 && e.notes.settings.scale == Scale::Major);
        // autoKey off: no more changes; switching on again re-listens
        e.autoKey = false;
        runEngine(e, melody(sr, {60}, 0.2), 6);
        CHECK(!e.keyLocked());
        CHECK(e.notes.settings.root == 7);
    }
    // --- sing-in-notes collector -> custom scale
    {
        Engine e; e.prepare(sr, 256);
        e.notes.settings.scale = Scale::Major; e.notes.settings.root = 0;
        CHECK(!e.applyCollectedNotes());                  // nothing collected
        CHECK(e.notes.settings.scale == Scale::Major);
        e.collector.start();
        auto ev = runEngine(e, melody(sr, {62, 64, 66, 69, 62, 66}, 0.25));
        CHECK(noteOns(ev) == (std::vector<int>{62, 64, 66, 69, 62, 66}));   // F# kept: chromatic while collecting
        const uint16_t want = (1 << 2) | (1 << 4) | (1 << 6) | (1 << 9);
        CHECK(e.uiCollectedMask.load() == want);
        CHECK(e.applyCollectedNotes());
        CHECK(!e.collector.isActive());
        CHECK(e.notes.settings.scale == Scale::Custom);
        CHECK(e.notes.settings.customMask == want);
        CHECK(e.notes.settings.root == 2);
        CHECK(!e.notes.chordsAvailable());               // D E F# A is no built-in scale
        ev = runEngine(e, melody(sr, {61, 67}, 0.25), 2);
        auto ons = noteOns(ev);
        CHECK(ons.size() == 2);
        if (ons.size() == 2) { CHECK(ons[0] == 62); CHECK(ons[1] == 66 || ons[1] == 69); }
    }
    // --- chords on their own channel with the melody note, bend on chords only
    {
        Engine e; e.prepare(sr, 256);
        auto& ns = e.notes.settings;
        ns.scale = Scale::Major; ns.chordsOn = true; ns.chords.channel = 2; ns.bend = BendMode::Exact;
        ns.bendTarget = BendTarget::Chords;
        auto ev = runEngine(e, melody(sr, {60}, 0.4, 0.2));
        CHECK(noteOns(ev, 1) == (std::vector<int>{60}));
        auto ch = noteOns(ev, 2); std::sort(ch.begin(), ch.end());
        CHECK(ch == (std::vector<int>{60, 64, 67}));
        for (auto& m : ev) if ((m.status & 0xF0) == 0xE0) CHECK((m.status & 0x0F) == 1);
        int balance = 0;
        for (auto& m : ev) { if ((m.status & 0xF0) == 0x90 && m.data2) ++balance; if ((m.status & 0xF0) == 0x80) --balance; }
        CHECK(balance == 0);
    }
}


// Voice range presets on the Engine (F51 / F47): applied in prepare() and between blocks; latency follows at once.
static void testEngineVoiceRange() {
    const double sr = 48000;
    Engine e;
    e.voiceRange = VoiceRange::Soprano;
    e.prepare(sr, 512);
    CHECK(e.latencySamples() == PitchTracker::latencySamplesFor(VoiceRange::Soprano, sr));
    CHECK(e.latencySamples() < int(0.020 * sr));
    CHECK(!e.notes.instrumentMode);
    e.notes.settings.scale = Scale::Major;
    auto x = melody(sr, {64, 67, 72}, 0.4);
    CHECK(noteOns(runEngine(e, x)) == (std::vector<int>{64, 67, 72}));
    // Change between blocks: latency reported at once, applied on the next block.
    e.voiceRange = VoiceRange::Instrument;
    CHECK(e.latencySamples() == PitchTracker::latencySamplesFor(VoiceRange::Instrument, sr));
    auto y = melody(sr, {33, 36, 40}, 0.5);   // A1 55 Hz, C2, E2: below the Full range for A1
    const auto lowOns = noteOns(runEngine(e, y));
    std::printf("instrument range, A1 C2 E2 ->"); for (int n : lowOns) std::printf(" %d", n); std::printf("\n");
    CHECK(lowOns == (std::vector<int>{33, 36, 40}));
    CHECK(e.notes.instrumentMode);
    CHECK(e.pitch.voiceRange() == VoiceRange::Instrument);
    CHECK(Engine::defaultStickiness(VoiceRange::Instrument) < Engine::defaultStickiness(VoiceRange::Tenor));
    e.voiceRange = VoiceRange::Full;
    runEngine(e, testsig::silence(sr, 0.05));
    CHECK(!e.notes.instrumentMode && e.latencySamples() == 1602);
    // Triggers + pitch: latency is the larger of the two.
    e.triggersOn = true;
    e.voiceRange = VoiceRange::Soprano;
    CHECK(e.latencySamples() == std::max(e.triggers.latencySamples(), PitchTracker::latencySamplesFor(VoiceRange::Soprano, sr)));
}

int main() {
    testEngineKeyFeatures();
    testEngineVoiceRange();
    const double sr = 48000;
    // --- melody: C4 E4 G4 with gaps
    {
        Engine e; e.prepare(sr, 512);
        e.pitchOn = true; e.notes.settings.scale = Scale::Major; e.notes.settings.root = 0;
        std::vector<float> x = testsig::silence(sr, 0.2);
        for (int m : {60, 64, 67}) { testsig::append(x, testsig::voice(sr, midiToHz(float(m)), 0.4)); testsig::append(x, testsig::silence(sr, 0.15)); }
        auto ev = runEngine(e, x);
        std::vector<int> ons;
        int balance = 0;
        for (auto& m : ev) {
            if ((m.status & 0xF0) == 0x90 && m.data2 > 0) { ons.push_back(m.data1); ++balance; }
            if ((m.status & 0xF0) == 0x80) --balance;
        }
        CHECK(ons.size() == 3);
        if (ons.size() == 3) { CHECK(ons[0] == 60); CHECK(ons[1] == 64); CHECK(ons[2] == 67); }
        CHECK(balance == 0);
        std::printf("melody notes:"); for (int n : ons) std::printf(" %d", n); std::printf("  latency=%d samples\n", e.latencySamples());
    }
    // --- chords on: one sung C4 in C major gives a C major triad
    {
        Engine e; e.prepare(sr, 256);
        e.notes.settings.scale = Scale::Major; e.notes.settings.chordsOn = true;
        std::vector<float> x = testsig::voice(sr, midiToHz(60), 0.5); testsig::append(x, testsig::silence(sr, 0.2));
        auto ev = runEngine(e, x);
        std::vector<int> ons; for (auto& m : ev) if ((m.status & 0xF0) == 0x90 && m.data2) ons.push_back(m.data1);
        std::sort(ons.begin(), ons.end());
        CHECK(ons.size() == 3);
        if (ons.size() == 3) { CHECK(ons[0] % 12 == 0); CHECK(std::count_if(ons.begin(), ons.end(), [](int n){return n%12==4;}) == 1); CHECK(std::count_if(ons.begin(), ons.end(), [](int n){return n%12==7;}) == 1); }
    }
    // --- expression only: CCs flow and stay on configured channel
    {
        Engine e; e.prepare(sr, 256);
        e.pitchOn = false; e.expressionOn = true; e.expression.settings.channel = 3;
        std::vector<float> x = testsig::voice(sr, 140, 0.6); testsig::append(x, testsig::silence(sr, 0.4));
        auto ev = runEngine(e, x);
        int ccs = 0; for (auto& m : ev) { CHECK((m.status & 0xF0) == 0xB0); CHECK((m.status & 0x0F) == 2); ++ccs; }
        CHECK(ccs > 5);
        std::printf("expression CCs: %d\n", ccs);
    }
    // --- triggers untrained: no output, no crash; serialize empty state round-trips
    {
        Engine e; e.prepare(sr, 128);
        e.pitchOn = false; e.triggersOn = true;
        std::vector<float> x = testsig::silence(sr, 0.1); auto n = testsig::voice(sr, 300, 0.05, 0.8); testsig::append(x, n); testsig::append(x, testsig::silence(sr, 0.2));
        auto ev = runEngine(e, x);
        CHECK(ev.empty());
        std::string s = e.triggers.serialize();
        CHECK(e.triggers.deserialize(s));
        CHECK(!e.triggers.deserialize("garbage\x01\x02"));
    }
    TEST_MAIN_END();
}
