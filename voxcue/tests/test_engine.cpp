// End-to-end: Engine with pitch + triggers + expression together, mixed block sizes.
#include "TestUtil.h"
#include "vox/Engine.h"
#include <algorithm>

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

int main() {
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
