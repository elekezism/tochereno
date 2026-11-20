// Headless tests for the plugin-side logic: MIDI capture clean-up, key suggestion, take segmentation,
// MIDI-file export, profiles, the preview synth, and the round-3 helpers (state migration, chord presets,
// chord-channel capture filter, calibration mapping, custom scales, chord names, capture latency compensation) and
// round 5 (auto-key migration, calibration trigger sensitivity, voice range helpers, factory profile versions, Learn
// guides). Run: VoxCuePluginTests (exit code 0 = all passed).

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "LearnContent.h"
#include "MidiCapture.h"
#include "ParamIDs.h"
#include "PluginLogic.h"
#include "PreviewSynth.h"
#include "Profiles.h"
#include "vox/Engine.h"

using namespace voxcue;
using namespace voxcue::capture;

namespace {

int passes = 0, failures = 0;

void check(bool ok, const char* what, int line) {
    if (ok) {
        ++passes;
    } else {
        ++failures;
        std::printf("  FAIL (line %d): %s\n", line, what);
    }
}
#define CHECK(cond) check((cond), #cond, __LINE__)

Note mk(double s, double e, int note, int ch = 1, int vel = 100) {
    Note n;
    n.start = s;
    n.end = e;
    n.note = note;
    n.channel = ch;
    n.velocity = vel;
    return n;
}

constexpr uint16_t kCh10 = uint16_t(1u << 9);

void testShortNoteRemoval() {
    std::printf("clean: short (ghost) note removal\n");
    CleanOptions o;
    o.minNoteMs = 40;
    std::vector<Note> in{mk(0.0, 0.5, 60), mk(0.60, 0.62, 74), mk(0.8, 1.3, 64), mk(1.5, 1.535, 65),
                         mk(1.7, 1.75, 67)};
    const auto out = cleanNotes(in, o);
    CHECK(out.size() == 3);
    bool has74 = false, has65 = false, has67 = false;
    for (const auto& n : out) {
        has74 = has74 || n.note == 74;
        has65 = has65 || n.note == 65;
        has67 = has67 || n.note == 67;
    }
    CHECK(!has74);   // 20 ms ghost
    CHECK(!has65);   // 35 ms
    CHECK(has67);    // 50 ms survives
}

void testMerge() {
    std::printf("clean: merge same-pitch fragments\n");
    CleanOptions o;
    auto out = cleanNotes({mk(0.0, 0.3, 60), mk(0.31, 0.6, 60)}, o);   // 10 ms gap
    CHECK(out.size() == 1);
    if (!out.empty()) CHECK(std::abs(out[0].end - 0.6) < 1e-9 && std::abs(out[0].start) < 1e-9);
    out = cleanNotes({mk(0.0, 0.3, 60), mk(0.35, 0.6, 60)}, o);        // 50 ms gap: separate notes
    CHECK(out.size() == 2);
    out = cleanNotes({mk(0.0, 0.3, 60), mk(0.31, 0.6, 62)}, o);        // different pitch: untouched
    CHECK(out.size() == 2);
}

void testTransitional() {
    std::printf("clean: transitional (passing) notes\n");
    CleanOptions o;
    auto out = cleanNotes({mk(0.0, 0.5, 60), mk(0.5, 0.56, 61), mk(0.56, 1.0, 62)}, o);
    CHECK(out.size() == 2);
    if (out.size() == 2) {
        CHECK(out[0].note == 60 && out[1].note == 62);
        CHECK(std::abs(out[0].end - 0.56) < 1e-9);   // previous note holds until the target
    }
    // A short note that is a leap away is not "transitional" (kept: 60 ms > minNoteMs).
    out = cleanNotes({mk(0.0, 0.5, 60), mk(0.5, 0.56, 67), mk(0.56, 1.0, 62)}, o);
    CHECK(out.size() == 3);
    // Neighbours too short: a run of quick notes is kept.
    out = cleanNotes({mk(0.0, 0.08, 60), mk(0.08, 0.14, 62), mk(0.14, 0.22, 64)}, o);
    CHECK(out.size() == 3);
}

void testPercussion() {
    std::printf("clean: trigger channel\n");
    CleanOptions o;
    o.percussionChannels = kCh10;
    const auto out = cleanNotes({mk(0.0, 0.015, 36, 10), mk(0.01, 0.025, 36, 10), mk(0.2, 0.215, 36, 10),
                                 mk(0.2, 0.215, 42, 10)},
                                o);
    CHECK(out.size() == 3);   // double hit merged, short trigger notes kept
}

void testKeySuggestion() {
    std::printf("key suggestion\n");
    std::vector<Note> cmaj;
    const int scale[] = {60, 62, 64, 65, 67, 69, 71, 72};
    double t = 0;
    for (int n : scale) { cmaj.push_back(mk(t, t + 0.25, n)); t += 0.25; }
    auto k = suggestKey(cmaj);
    std::printf("  C major run -> %s (%.2f)\n", k.name().toRawUTF8(), double(k.score));
    CHECK(k.valid() && k.root == 0 && !k.minor);

    std::vector<Note> amin;
    const int am[] = {57, 59, 60, 62, 64, 65, 67, 69, 64, 60, 57};
    t = 0;
    for (int n : am) { amin.push_back(mk(t, t + ((n % 12) == 9 ? 0.6 : 0.25), n)); t += 0.6; }
    k = suggestKey(amin);
    std::printf("  A minor phrase -> %s (%.2f)\n", k.name().toRawUTF8(), double(k.score));
    CHECK(k.root == 9 && k.minor);

    std::vector<Note> dmaj;
    t = 0;
    for (int n : scale) { dmaj.push_back(mk(t, t + 0.25, n + 2)); t += 0.25; }
    k = suggestKey(dmaj);
    CHECK(k.root == 2 && !k.minor);

    // drums are ignored
    std::vector<Note> drums{mk(0, 0.1, 36, 10), mk(0.2, 0.3, 38, 10)};
    CHECK(!suggestKey(drums, kCh10).valid());

    KeyGuess a;
    a.root = 9; a.minor = true;
    CHECK(transposeToRoot(a, 0) == 3);
    a.root = 7;
    CHECK(transposeToRoot(a, 0) == 5);
    a.root = 6;
    CHECK(transposeToRoot(a, 0) == -6);
    a.root = 2;
    CHECK(transposeToRoot(a, 0) == -2);
}

void testQuantise() {
    std::printf("quantise 1/16\n");
    const auto q = quantiseNotes({mk(0.13, 0.36, 60), mk(0.51, 0.52, 62)}, 120.0, 4);   // grid 0.125 s
    CHECK(q.size() == 2);
    if (q.size() == 2) {
        CHECK(std::abs(q[0].start - 0.125) < 1e-9 && std::abs(q[0].end - 0.375) < 1e-9);
        CHECK(std::abs(q[1].start - 0.5) < 1e-9 && std::abs(q[1].end - 0.625) < 1e-9);   // min one step
    }
}

Event ev(double sec, int status, int d1, int d2, double sr = 48000.0) {
    Event e;
    e.samplePos = juce::int64(sec * sr);
    e.status = uint8_t(status);
    e.data1 = uint8_t(d1);
    e.data2 = uint8_t(d2);
    return e;
}

void feedNote(MidiCapture& c, double on, double off, int note, int ch = 1) {
    c.handle(ev(on, 0x90 | (ch - 1), note, 100));
    c.handle(ev(off, 0x80 | (ch - 1), note, 0));
}

void testSegmentationAndExport() {
    std::printf("capture: takes, filters, export\n");
    MidiCapture cap;
    Settings s;   // all modes, pitch ch 1, triggers ch 10, gap 2 s
    cap.setSampleRate(48000.0);
    cap.setSettings(s);

    // Take A: C major run with a ghost note and a fragmented note, plus a CC and a trigger.
    const int scale[] = {60, 62, 64, 65, 67, 69, 71, 72};
    double t = 0.0;
    for (int n : scale) { feedNote(cap, t, t + 0.24, n); t += 0.25; }
    feedNote(cap, 2.05, 2.065, 75);    // 15 ms ghost
    feedNote(cap, 2.1, 2.3, 72);
    feedNote(cap, 2.31, 2.6, 72);      // fragment of the same note
    feedNote(cap, 0.5, 0.58, 36, 10);  // kick
    cap.handle(ev(0.3, 0xB0, 11, 64)); // CC (recorded, does not extend the take)
    cap.update(juce::int64(3.0 * 48000));
    CHECK(cap.isRecording());          // only 0.4 s of silence so far
    cap.update(juce::int64(4.7 * 48000));
    CHECK(!cap.isRecording());
    CHECK(cap.takes().size() == 1);

    // Take B after a gap
    feedNote(cap, 6.0, 6.5, 69);
    feedNote(cap, 6.5, 7.0, 72);
    cap.update(juce::int64(9.5 * 48000));
    CHECK(cap.takes().size() == 2);

    if (cap.takes().size() == 2) {
        const Take& a = cap.takes()[1];   // newest first
        CHECK(a.id == 1);
        CHECK(a.raw.size() == 12);
        CHECK(a.cleaned.size() == 10);    // ghost removed, fragment merged
        CHECK(a.controls.size() == 1);
        CHECK(a.key.valid() && a.key.root == 0 && !a.key.minor);
        CHECK(std::abs(a.lengthSec - 2.6) < 0.01);

        // Export -> re-read
        auto tmp = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("voxcue_test_take.mid");
        CHECK(writeMidiFile(a, tmp));
        juce::MidiFile mf;
        juce::FileInputStream in(tmp);
        CHECK(in.openedOk() && mf.readFrom(in));
        CHECK(mf.getTimeFormat() == 960);
        CHECK(mf.getNumTracks() == 3);    // tempo + ch1 + ch10
        int noteOns = 0;
        double firstOnTick = -1;
        for (int i = 0; i < mf.getNumTracks(); ++i)
            for (const auto* e : *mf.getTrack(i))
                if (e->message.isNoteOn()) {
                    ++noteOns;
                    if (e->message.getNoteNumber() == 62) firstOnTick = e->message.getTimeStamp();
                }
        CHECK(noteOns == int(a.cleaned.size()));
        CHECK(std::abs(firstOnTick - 0.25 * 2.0 * 960.0) < 1.0);   // 0.25 s at 120 bpm = half a beat
        juce::MidiMessageSequence tempos;
        mf.findAllTempoEvents(tempos);
        CHECK(tempos.getNumEvents() == 1
              && std::abs(tempos.getEventPointer(0)->message.getTempoSecondsPerQuarterNote() - 0.5) < 1e-6);
        tmp.deleteFile();

        // Raw + quantised + transposed export keeps every raw note
        Take b = a;
        b.useCleaned = false;
        b.quantise = true;
        b.transpose = 3;
        const auto mf2 = makeMidiFile(b);
        int ons = 0, kick = 0, transposedC = 0;
        for (int i = 0; i < mf2.getNumTracks(); ++i)
            for (const auto* e : *mf2.getTrack(i))
                if (e->message.isNoteOn()) {
                    ++ons;
                    kick += e->message.getNoteNumber() == 36 ? 1 : 0;   // drums are never transposed
                    transposedC += e->message.getNoteNumber() == 63 ? 1 : 0;
                }
        CHECK(ons == 12);   // raw keeps the ghost and both fragments (they land on different 1/16 steps)
        CHECK(kick == 1);
        CHECK(transposedC == 1);
        std::printf("  file name: %s\n", suggestedFileName(b).toRawUTF8());
    }

    // Mode filter: triggers only
    s.capturePitch = s.captureChords = false;
    cap.setSettings(s);
    feedNote(cap, 12.0, 12.5, 60);
    cap.update(juce::int64(15.0 * 48000));
    CHECK(cap.takes().size() == 2);   // pitch note ignored
    feedNote(cap, 16.0, 16.08, 38, 10);
    cap.update(juce::int64(19.0 * 48000));
    CHECK(cap.takes().size() == 3);
    if (cap.takes().size() == 3) CHECK(cap.takes()[0].raw.size() == 1 && cap.takes()[0].raw[0].channel == 10);

    // Disarmed: nothing is recorded
    s = Settings{};
    s.armed = false;
    cap.setSettings(s);
    feedNote(cap, 20.0, 20.5, 60);
    cap.update(juce::int64(25.0 * 48000));
    CHECK(cap.takes().size() == 3);

    // Host transport: take opens on Play (waits for the first note), closes on Stop, bar-aligned.
    s.armed = true;
    cap.setSettings(s);
    Event play = ev(30.0, 0, 0, 0);
    play.flags = Event::transport | Event::hostPlaying | Event::hasPpq;
    play.bpm = 100.0;
    play.ppq = 5.0;   // one beat into bar 2
    cap.handle(play);
    cap.update(juce::int64(34.0 * 48000));
    CHECK(cap.isRecording());   // still waiting: started by the host
    feedNote(cap, 34.5, 35.0, 64);
    Event stop = ev(35.2, 0, 0, 0);
    stop.flags = Event::transport;
    cap.handle(stop);
    CHECK(!cap.isRecording());
    if (cap.takes().size() == 4) {
        const Take& h = cap.takes()[0];
        CHECK(h.bpmFromHost && std::abs(h.bpm - 100.0) < 1e-9 && h.hasPpq);
        const auto r = renderTake(h);
        CHECK(std::abs(r.leadInSec - 0.6) < 1e-9);                 // 1 beat at 100 bpm
        CHECK(r.notes.size() == 1 && std::abs(r.notes[0].start - (0.6 + 4.5)) < 1e-6);
    } else {
        CHECK(false);
    }

    // Clip history is capped at 20 takes
    for (int i = 0; i < 25; ++i) {
        const double base = 100.0 + i * 5.0;
        feedNote(cap, base, base + 0.3, 60);
        cap.update(juce::int64((base + 3.0) * 48000));
    }
    CHECK(int(cap.takes().size()) == MidiCapture::kMaxTakes);
    const int newest = cap.takes().front().id;
    CHECK(cap.removeTake(newest) && cap.findTake(newest) == nullptr);

    // Temp export used by drag-and-drop
    const auto f = MidiCapture::exportToTemp(cap.takes().front());
    CHECK(f.existsAsFile() && f.getSize() > 20);
    f.deleteFile();
}

void testFifo() {
    std::printf("event fifo\n");
    EventFifo fifo(16);
    int pushed = 0;
    for (int i = 0; i < 20; ++i) pushed += fifo.push(ev(i * 0.01, 0x90, 60, 100)) ? 1 : 0;
    CHECK(pushed == 15);   // AbstractFifo keeps one slot free
    CHECK(fifo.dropped() == 5);
    Event out[32];
    CHECK(fifo.pop(out, 32) == 15);
    CHECK(out[3].samplePos == juce::int64(0.03 * 48000.0));
    CHECK(fifo.pop(out, 32) == 0);
}

void testProfiles() {
    std::printf("profiles\n");
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("voxcue_profiles_test");
    dir.deleteRecursively();
    ProfileManager pm(dir);
    juce::XmlElement state("VoxCue");
    state.createNewChildElement("PARAM")->setAttribute("id", "octave");
    CHECK(pm.save("My Song", state));
    CHECK(pm.exists("My Song"));
    CHECK(pm.list() == juce::StringArray("My Song"));
    auto loaded = pm.load("My Song");
    CHECK(loaded != nullptr && loaded->hasTagName("VoxCue") && loaded->getChildByName("PARAM") != nullptr);
    CHECK(pm.uniqueName("My Song") == "My Song 2");
    CHECK(pm.rename("My Song", "Live Set"));
    CHECK(!pm.exists("My Song") && pm.exists("Live Set"));
    CHECK(!pm.save("   ", state));
    CHECK(ProfileManager::sanitise("a/b:c") .isNotEmpty());

    auto make = [] {
        std::vector<ProfileManager::Factory> v;
        for (const char* n : {"Beatbox Kit", "Melody \xe2\x80\x93 Major Key"}) {
            ProfileManager::Factory f;
            f.name = juce::String::fromUTF8(n);
            f.state = std::make_unique<juce::XmlElement>("VoxCue");
            v.push_back(std::move(f));
        }
        return v;
    };
    CHECK(pm.installFactoryProfiles(make) == 2);
    CHECK(pm.installFactoryProfiles(make) == 0);   // only once
    CHECK(pm.list().size() == 3);
    CHECK(pm.remove("Beatbox Kit") && pm.list().size() == 2);
    CHECK(pm.installFactoryProfiles(make) == 0);   // deleted factory profiles stay deleted
    dir.deleteRecursively();
}

double rms(const std::vector<float>& v, size_t from, size_t to) {
    double s = 0;
    for (size_t i = from; i < to; ++i) s += double(v[i]) * double(v[i]);
    return std::sqrt(s / double(std::max<size_t>(1, to - from)));
}

void testSynth() {
    std::printf("preview synth\n");
    PreviewSynth synth;
    synth.prepare(48000.0);
    synth.setTriggerChannel(10);
    const int block = 480;
    std::vector<float> out(48000 * 3, 0.0f);
    bool finite = true;
    for (int b = 0; b * block < int(out.size()); ++b) {
        juce::MidiBuffer m;
        if (b == 0) {
            m.addEvent(juce::MidiMessage::noteOn(1, 60, juce::uint8(100)), 10);
            for (int d : {36, 38, 42, 46, 39, 50}) m.addEvent(juce::MidiMessage::noteOn(10, d, juce::uint8(110)), 20);
        }
        if (b == 20) m.addEvent(juce::MidiMessage::pitchWheel(1, 12000), 0);
        if (b == 50) m.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
        synth.render(m, out.data() + b * block, block);
    }
    for (float x : out) finite = finite && std::isfinite(x) && std::abs(x) <= 1.0f;
    const double early = rms(out, 0, 24000), late = rms(out, 48000 * 2, 48000 * 3);
    std::printf("  rms first 0.5 s %.4f, last second %.6f, voices left %d\n", early, late, synth.activeVoices());
    CHECK(finite);
    CHECK(early > 0.02);
    CHECK(late < 1e-4);
    CHECK(synth.activeVoices() == 0);

    // 9 simultaneous notes: voice stealing keeps 8
    juce::MidiBuffer m;
    for (int i = 0; i < 9; ++i) m.addEvent(juce::MidiMessage::noteOn(1, 60 + i, juce::uint8(100)), i);
    std::vector<float> tmp(512, 0.0f);
    synth.render(m, tmp.data(), 512);
    CHECK(synth.activeVoices() == PreviewSynth::kVoices);
}

//==============================================================================
// Round 3: pure helpers behind the processor / editor
float xmlParam(const juce::XmlElement& x, const char* id) { return logic::stateParam(x, id, -999.0f); }
bool near(float a, float b) { return std::abs(a - b) < 1.0e-4f; }

void testStateMigration() {
    std::printf("logic: legacy state migration\n");
    {
        auto x = juce::parseXML("<VoxCue><PARAM id=\"vowelOn\" value=\"0\"/><PARAM id=\"envOn\" value=\"1\"/>"
                                "<PARAM id=\"hysteresis\" value=\"55\"/><PARAM id=\"chordDeg2\" value=\"8\"/></VoxCue>");
        CHECK(x != nullptr);
        if (x != nullptr) {
            const int added = logic::migrateLegacyState(*x);
            CHECK(added == 6);   // aOn/eOn/oOn, pitchAdvanced, chordPreset, autoKey
            CHECK(near(xmlParam(*x, pid::aOn), 0.0f));
            CHECK(near(xmlParam(*x, pid::eOn), 0.0f));
            CHECK(near(xmlParam(*x, pid::oOn), 0.0f));
            CHECK(near(xmlParam(*x, pid::envOn), 1.0f));           // untouched
            CHECK(near(xmlParam(*x, pid::pitchAdvanced), 1.0f));   // hand-tuned hysteresis kept
            CHECK(near(xmlParam(*x, pid::chordPreset), float(int(vox::ChordPreset::Custom))));
            CHECK(near(xmlParam(*x, pid::autoKey), 0.0f));          // old project: auto key stays off
            CHECK(logic::migrateLegacyState(*x) == 0);         // idempotent
        }
    }
    {
        auto x = juce::parseXML("<VoxCue><PARAM id=\"vowelOn\" value=\"1\"/><PARAM id=\"hysteresis\" value=\"40\"/>"
                                "<PARAM id=\"minNoteMs\" value=\"35\"/></VoxCue>");
        if (x != nullptr) {
            CHECK(logic::migrateLegacyState(*x) == 4);
            CHECK(near(xmlParam(*x, pid::aOn), 1.0f) && near(xmlParam(*x, pid::oOn), 1.0f));
            CHECK(near(xmlParam(*x, pid::pitchAdvanced), -999.0f));   // defaults: Stickiness drives them
            CHECK(near(xmlParam(*x, pid::chordPreset), -999.0f));     // all Auto: Triads default fits
        }
    }
    {   // a round-5 state that has auto key on keeps it
        auto x = juce::parseXML("<VoxCue><PARAM id=\"autoKey\" value=\"1\"/><PARAM id=\"aOn\" value=\"1\"/>"
                                "<PARAM id=\"stickiness\" value=\"0.5\"/><PARAM id=\"chordPreset\" value=\"0\"/></VoxCue>");
        if (x != nullptr) {
            CHECK(logic::migrateLegacyState(*x) == 0);
            CHECK(near(xmlParam(*x, pid::autoKey), 1.0f));
        }
    }
    {   // a round-3 state is left alone, even with vowelOn present (only the missing autoKey is pinned off)
        auto x = juce::parseXML("<VoxCue><PARAM id=\"vowelOn\" value=\"0\"/><PARAM id=\"aOn\" value=\"1\"/>"
                                "<PARAM id=\"stickiness\" value=\"0.3\"/><PARAM id=\"hysteresis\" value=\"70\"/>"
                                "<PARAM id=\"chordPreset\" value=\"2\"/><PARAM id=\"chordDeg1\" value=\"3\"/></VoxCue>");
        if (x != nullptr) {
            CHECK(logic::migrateLegacyState(*x) == 1);
            CHECK(near(xmlParam(*x, pid::autoKey), 0.0f));
            CHECK(near(xmlParam(*x, pid::aOn), 1.0f));
            CHECK(near(xmlParam(*x, pid::eOn), -999.0f));
        }
    }
}

void testChordPresets() {
    std::printf("logic: chord preset -> degree parameters\n");
    using Q = vox::ChordQuality;
    int d[7];
    logic::presetDegreeValues(int(vox::ChordPreset::PopBasic), vox::Scale::Major, d);
    const int popMajor[7] = {int(Q::Major), int(Q::Min7), int(Q::Minor), int(Q::Add9), int(Q::Major), int(Q::Min7),
                             int(Q::Dim)};
    CHECK(std::equal(d, d + 7, popMajor));
    logic::presetDegreeValues(int(vox::ChordPreset::Sevenths), vox::Scale::Dorian, d);
    CHECK(std::all_of(d, d + 7, [](int v) { return v == int(Q::Auto7); }));

    logic::ChordPresetSync sync;
    int deg[7] = {0, 0, 0, 0, 0, 0, 0};
    auto a = sync.update(int(vox::ChordPreset::Triads), vox::Scale::Major, deg);
    CHECK(!a.writeDegrees && !a.setCustom);
    // choosing Pop Basic fills the degrees
    a = sync.update(int(vox::ChordPreset::PopBasic), vox::Scale::Major, deg);
    CHECK(a.writeDegrees && !a.setCustom && std::equal(a.degrees, a.degrees + 7, popMajor));
    std::copy(a.degrees, a.degrees + 7, deg);
    a = sync.update(int(vox::ChordPreset::PopBasic), vox::Scale::Major, deg);
    CHECK(!a.writeDegrees && !a.setCustom);
    // switching the key to natural minor re-applies the preset for that scale
    a = sync.update(int(vox::ChordPreset::PopBasic), vox::Scale::NaturalMinor, deg);
    CHECK(a.writeDegrees && a.degrees[0] == int(Q::Minor) && a.degrees[1] == int(Q::Dim));
    std::copy(a.degrees, a.degrees + 7, deg);
    // editing one degree by hand turns the preset into Custom
    deg[3] = int(Q::Sus4);
    a = sync.update(int(vox::ChordPreset::PopBasic), vox::Scale::NaturalMinor, deg);
    CHECK(a.setCustom && !a.writeDegrees);
    a = sync.update(int(vox::ChordPreset::Custom), vox::Scale::NaturalMinor, deg);
    CHECK(!a.setCustom && !a.writeDegrees);
    a = sync.update(int(vox::ChordPreset::Custom), vox::Scale::Major, deg);   // key change keeps a custom table
    CHECK(!a.setCustom && !a.writeDegrees);
    // a freshly loaded state whose degrees don't match its preset is never overwritten
    sync.reset();
    a = sync.update(int(vox::ChordPreset::Triads), vox::Scale::Major, deg);
    CHECK(a.setCustom && !a.writeDegrees);
}

void testChordChannelCapture() {
    std::printf("logic: chord-channel capture filter\n");
    Settings s;
    logic::applyCaptureMode(s, 2, 1, 3, 10, true);   // Chords mode, chords on channel 3
    CHECK(s.captureChords && !s.capturePitch && !s.captureTriggers);
    CHECK(s.pitchChannel == 1 && s.chordChannel == 3 && s.triggerChannel == 10);
    {
        MidiCapture cap;
        cap.setSampleRate(48000.0);
        cap.setSettings(s);
        feedNote(cap, 0.0, 0.5, 60, 1);   // melody
        feedNote(cap, 0.0, 0.5, 64, 3);   // chord notes
        feedNote(cap, 0.0, 0.5, 67, 3);
        feedNote(cap, 0.1, 0.2, 36, 10);  // trigger
        cap.update(juce::int64(4.0 * 48000));
        CHECK(cap.takes().size() == 1);
        if (!cap.takes().empty()) {
            const auto& t = cap.takes().front();
            CHECK(t.raw.size() == 2);
            bool onlyCh3 = true;
            for (const auto& n : t.raw) onlyCh3 = onlyCh3 && n.channel == 3;
            CHECK(onlyCh3);
        }
    }
    logic::applyCaptureMode(s, 1, 1, 3, 10, true);   // Pitch: melody channel only
    CHECK(s.capturePitch && !s.captureChords);
    {
        MidiCapture cap;
        cap.setSampleRate(48000.0);
        cap.setSettings(s);
        feedNote(cap, 0.0, 0.5, 60, 1);
        feedNote(cap, 0.0, 0.5, 64, 3);
        cap.update(juce::int64(4.0 * 48000));
        CHECK(cap.takes().size() == 1 && cap.takes().front().raw.size() == 1
              && cap.takes().front().raw.front().channel == 1);
    }
    logic::applyCaptureMode(s, 2, 2, 0, 10, true);   // chord channel 0 = the note channel
    CHECK(s.chordChannel == 2 && s.captureChords);
    logic::applyCaptureMode(s, 2, 1, 3, 10, false);  // chords off: Chords mode records nothing
    CHECK(!s.captureChords && !s.capturePitch && !s.captureTriggers);
    logic::applyCaptureMode(s, 0, 1, 0, 10, false);
    CHECK(s.capturePitch && s.captureTriggers && !s.captureChords);
}

void testCalibrationMapping() {
    std::printf("logic: calibration -> parameters\n");
    vox::CalibrationResult r;
    r.ok = true;
    r.suggestedInputGainDb = 9.5f;
    r.suggestedPitchGateDb = -47.0f;
    r.suggestedTriggerGateDb = -41.0f;
    r.suggestedExprFloorDb = -55.0f;
    r.suggestedExprCeilDb = -9.0f;
    auto c = logic::calibrationParams(r);
    CHECK(near(c.inputGainDb, 9.5f) && near(c.noteGateDb, -47.0f) && near(c.trigGateDb, -41.0f));
    CHECK(near(c.exprFloorDb, -55.0f) && near(c.exprCeilDb, -9.0f));
    r.suggestedInputGainDb = 40.0f;      // clamped to the parameter ranges
    r.suggestedPitchGateDb = -120.0f;
    r.suggestedTriggerGateDb = 5.0f;
    r.suggestedExprFloorDb = -2.0f;      // floor max -10
    r.suggestedExprCeilDb = -30.0f;      // below floor + 6 -> raised
    c = logic::calibrationParams(r);
    CHECK(near(c.inputGainDb, 24.0f) && near(c.noteGateDb, -90.0f) && near(c.trigGateDb, 0.0f));
    CHECK(near(c.exprFloorDb, -10.0f) && near(c.exprCeilDb, -4.0f));
    CHECK(!c.setTrigSensitivity);   // no events found: keep the user's sensitivity

    // Round 5: trigger sensitivity from the dynamic range, only with enough separate events.
    r.eventCount = 3;
    r.suggestedTriggerSensitivity = 0.8f;
    CHECK(!logic::calibrationParams(r).setTrigSensitivity);
    r.eventCount = logic::kMinCalibrationEvents;
    c = logic::calibrationParams(r);
    CHECK(c.setTrigSensitivity && near(c.trigSensitivity, 0.8f));
    r.eventCount = 12;
    r.suggestedTriggerSensitivity = 1.4f;   // clamped to the parameter range
    CHECK(near(logic::calibrationParams(r).trigSensitivity, 1.0f));
}

void testVoiceRange() {
    std::printf("logic: voice range helpers\n");
    const int full = int(vox::VoiceRange::Full), tenor = int(vox::VoiceRange::Tenor),
              soprano = int(vox::VoiceRange::Soprano), instr = int(vox::VoiceRange::Instrument);
    CHECK(logic::voiceRangeFromParam(99) == vox::VoiceRange::Instrument);
    CHECK(logic::voiceRangeFromParam(-3) == vox::VoiceRange::Full);
    const double fullMs = logic::voiceRangeLatencyMs(full, 48000.0);
    const double sopMs = logic::voiceRangeLatencyMs(soprano, 48000.0);
    const double insMs = logic::voiceRangeLatencyMs(instr, 48000.0);
    CHECK(fullMs > 30.0 && fullMs < 36.0);   // documented: 33.4 ms
    CHECK(sopMs > 11.0 && sopMs < 16.0);     // 13.4 ms
    CHECK(insMs > fullMs);                    // 50 ms
    CHECK(std::abs(logic::voiceRangeLatencyMs(tenor, 44100.0) - logic::voiceRangeLatencyMs(tenor, 48000.0)) < 1.5);
    CHECK(logic::voiceRangeDescription(tenor).startsWith("Tenor ("));
    CHECK(logic::voiceRangeDescription(tenor).endsWith("Hz)"));

    // Instrument picked with untouched stickiness -> instrument default; touched -> left alone.
    const float instDef = vox::Engine::defaultStickiness(vox::VoiceRange::Instrument);
    CHECK(instDef < 0.5f);
    CHECK(near(logic::stickinessForRangeChange(full, instr, 0.5f), instDef));
    CHECK(logic::stickinessForRangeChange(full, instr, 0.7f) < 0.0f);
    CHECK(logic::stickinessForRangeChange(full, tenor, 0.5f) < 0.0f);          // voice -> voice: same default
    CHECK(near(logic::stickinessForRangeChange(instr, soprano, instDef), 0.5f)); // back to a voice range
    CHECK(logic::stickinessForRangeChange(instr, soprano, 0.4f) < 0.0f);
}

void testFactoryVersions() {
    std::printf("profiles: factory set versions\n");
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("voxcue_factory_test");
    dir.deleteRecursively();
    ProfileManager pm(dir);
    auto make = [](bool withNew) {
        return [withNew] {
            std::vector<ProfileManager::Factory> v;
            for (const char* n : {"A", "B", "New"}) {
                if (!withNew && juce::String(n) == "New") continue;
                ProfileManager::Factory f;
                f.name = n;
                f.state = std::make_unique<juce::XmlElement>("VoxCue");
                f.version = juce::String(n) == "New" ? 2 : 1;
                v.push_back(std::move(f));
            }
            return v;
        };
    };
    CHECK(pm.installFactoryProfiles(make(false)) == 2);   // round-3 install
    CHECK(pm.remove("B"));
    // a round-3 marker without a version line counts as set 1
    dir.getChildFile(".factory-profiles-v1").replaceWithText("VoxCue factory profiles installed.\n");
    CHECK(pm.installFactoryProfiles(make(true)) == 1);    // only the new profile; deleted B stays deleted
    CHECK(pm.exists("New") && !pm.exists("B"));
    CHECK(pm.remove("New"));
    CHECK(pm.installFactoryProfiles(make(true)) == 0);    // set 2 recorded: stays deleted
    CHECK(pm.installFactoryProfiles(make(true), true) == 3);
    dir.deleteRecursively();
    ProfileManager fresh(dir);
    CHECK(fresh.installFactoryProfiles(make(true)) == 3);   // new machine: everything
    dir.deleteRecursively();
}

void testLearnGuides() {
    std::printf("learn: guides\n");
    CHECK(learn::numGuides() == 8);
    juce::StringArray titles;
    for (int i = 0; i < learn::numGuides(); ++i) {
        const auto t = juce::String::fromUTF8(learn::guide(i).title);
        const auto b = learn::bodyText(i);
        CHECK(t.isNotEmpty() && t.length() <= 32);
        CHECK(b.length() > 200 && b.length() < 2200);
        CHECK(!b.containsIgnoreCase("http"));   // no external links / assets
        titles.add(t);
    }
    CHECK(titles.contains("Getting started in FL Studio"));
    CHECK(learn::bodyText(0).contains("Output port"));
    CHECK(learn::bodyText(1).contains("soft") && learn::bodyText(1).contains("loud"));
    CHECK(learn::bodyText(5).contains("Link to controller") && learn::bodyText(5).contains("MAP"));
    CHECK(&learn::guide(-1) == &learn::guide(0) && &learn::guide(100) == &learn::guide(learn::numGuides() - 1));
}

void testKeysAndChordNames() {
    std::printf("logic: custom scales and chord names\n");
    const int major = int(vox::Scale::Major), custom = int(vox::Scale::Custom);
    const uint16_t cMajor = vox::scaleMask(vox::Scale::Major, 0);
    CHECK(logic::activeMask(major, 0, 0) == cMajor);
    CHECK(logic::toggledCustomMask(major, 0, 0, 6) == uint16_t(cMajor | (1u << 6)));    // add F#
    CHECK(logic::toggledCustomMask(major, 0, 0, 5) == uint16_t(cMajor & ~(1u << 5)));   // remove F
    CHECK(logic::toggledCustomMask(custom, 0, 1 << 4, 4) == uint16_t(1u << 4));         // last note stays
    CHECK(logic::maskNoteNames(cMajor) == "C D E F G A B");
    CHECK(logic::maskIsMinor(vox::scaleMask(vox::Scale::NaturalMinor, 9), 9));
    vox::Scale sc;
    int r = -1;
    CHECK(logic::chordScale(custom, 9, vox::scaleMask(vox::Scale::NaturalMinor, 9), sc, r));
    CHECK(!logic::chordScale(custom, 0, 0x0007, sc, r));   // C C# D matches no scale: chords unavailable

    const juce::String dash = juce::String::fromUTF8(" \xe2\x80\x93 ");
    using Q = vox::ChordQuality;
    CHECK(logic::chordDegreeLabel(1, 0, vox::Scale::Major, Q::Min7) == "ii7" + dash + "Dm7");
    CHECK(logic::chordDegreeLabel(0, 0, vox::Scale::Major, Q::Auto) == "I" + dash + "C");
    CHECK(logic::chordDegreeLabel(4, 0, vox::Scale::Major, Q::Auto7) == "V7" + dash + "G7");
    CHECK(logic::chordDegreeLabel(6, 0, vox::Scale::Major, Q::Auto) == juce::String::fromUTF8("vii\xc2\xb0") + dash + "Bdim");
    CHECK(logic::chordDegreeLabel(5, 7, vox::Scale::Major, Q::Auto) == "vi" + dash + "Em");   // G major
    CHECK(logic::chordDegreeLabel(3, 0, vox::Scale::Major, Q::Add9) == "IVadd9" + dash + "Fadd9");
}

void testCaptureLatencyCompensation() {
    std::printf("capture: latency compensation\n");
    Settings s;
    s.pitchLatencySamples = 4800;   // 100 ms
    s.triggerLatencySamples = 960;  // 20 ms
    MidiCapture cap;
    cap.setSampleRate(48000.0);
    cap.setSettings(s);
    Event on = ev(1.0, 0x90, 60, 100);
    on.bpm = 120.0;
    on.ppq = 4.5;
    on.flags = Event::hostPlaying | Event::hasPpq;
    cap.handle(on);
    feedNote(cap, 1.05, 1.06, 36, 10);   // trigger: 30 ms after the (compensated) take start
    cap.handle(ev(1.5, 0x80, 60, 0));
    cap.update(juce::int64(5.0 * 48000));
    CHECK(cap.takes().size() == 1);
    if (!cap.takes().empty()) {
        const auto& t = cap.takes().front();
        CHECK(std::abs(t.startPpq - 4.3) < 1e-6);   // 100 ms earlier at 120 bpm = 0.2 beats
        bool trigOk = false;
        for (const auto& n : t.raw)
            if (n.channel == 10) trigOk = std::abs(n.start - (1.05 - 0.02 - 0.9)) < 0.002;
        CHECK(trigOk);
    }
}

} // namespace

int main() {
    testShortNoteRemoval();
    testMerge();
    testTransitional();
    testPercussion();
    testKeySuggestion();
    testQuantise();
    testFifo();
    testSegmentationAndExport();
    testProfiles();
    testSynth();
    testStateMigration();
    testChordPresets();
    testChordChannelCapture();
    testCalibrationMapping();
    testVoiceRange();
    testFactoryVersions();
    testLearnGuides();
    testKeysAndChordNames();
    testCaptureLatencyCompensation();
    std::printf("\n%d checks passed, %d failed\n", passes, failures);
    return failures == 0 ? 0 : 1;
}
