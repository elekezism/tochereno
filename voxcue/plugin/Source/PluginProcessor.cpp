#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <algorithm>
#include <cmath>

namespace voxcue {

juce::StringArray keyNames() {
    return {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
}

bool scaleIsMinor(int scaleIndex) {
    const auto sc = vox::Scale(juce::jlimit(0, int(vox::Scale::Count) - 1, scaleIndex));
    const auto& steps = vox::scaleSteps(sc);
    const bool m3 = std::find(steps.begin(), steps.end(), 3) != steps.end();
    const bool M3 = std::find(steps.begin(), steps.end(), 4) != steps.end();
    return m3 && !M3;
}

juce::String midiNoteName(int note) {
    if (note < 0 || note > 127) return "-";
    return juce::MidiMessage::getMidiNoteName(note, true, true, 5);   // FL Studio: 60 = C5
}

namespace {

constexpr int kDefaultSlotNotes[vox::kMaxTriggerSlots] = {36, 38, 42, 46, 45, 39, 37, 56};
const char* const kDefaultSlotNames[vox::kMaxTriggerSlots] = {"Kick", "Snare", "Hat", "Open Hat",
                                                              "Tom", "Clap", "Rim", "Perc"};

juce::StringArray scaleChoices() {
    juce::StringArray a;
    for (int i = 0; i < int(vox::Scale::Count); ++i) a.add(vox::scaleName(vox::Scale(i)));
    return a;
}

juce::StringArray voicingChoices() {
    juce::StringArray a;
    for (int i = 0; i < int(vox::Voicing::Count); ++i) a.add(vox::voicingName(vox::Voicing(i)));
    return a;
}

juce::StringArray qualityChoices() {
    juce::StringArray a;
    for (int i = 0; i < int(vox::ChordQuality::Count); ++i) a.add(vox::chordQualityName(vox::ChordQuality(i)));
    return a;
}

using APF = juce::AudioParameterFloat;
using APB = juce::AudioParameterBool;
using APC = juce::AudioParameterChoice;
using API = juce::AudioParameterInt;
using Attr = juce::AudioParameterFloatAttributes;

std::unique_ptr<APF> floatParam(const juce::String& id, const juce::String& name, float lo, float hi, float def,
                                const juce::String& unit, float step = 0.0f, float skewCentre = 0.0f) {
    juce::NormalisableRange<float> r(lo, hi, step);
    if (skewCentre > lo && skewCentre < hi) r.setSkewForCentre(skewCentre);
    return std::make_unique<APF>(juce::ParameterID{id, 1}, name, r, def, Attr().withLabel(unit));
}

std::unique_ptr<API> intParam(const juce::String& id, const juce::String& name, int lo, int hi, int def) {
    return std::make_unique<API>(juce::ParameterID{id, 1}, name, lo, hi, def);
}

std::unique_ptr<APB> boolParam(const juce::String& id, const juce::String& name, bool def) {
    return std::make_unique<APB>(juce::ParameterID{id, 1}, name, def);
}

std::unique_ptr<APC> choiceParam(const juce::String& id, const juce::String& name, const juce::StringArray& c, int def) {
    return std::make_unique<APC>(juce::ParameterID{id, 1}, name, c, def);
}

} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout VoxCueProcessor::createLayout() {
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    const vox::NoteSettings ns;
    const vox::TriggerSettings ts;
    const vox::ExpressionSettings es;

    auto engineGroup = std::make_unique<juce::AudioProcessorParameterGroup>("engine", "Engine", "|");
    engineGroup->addChild(boolParam(pid::pitchOn, "Pitch On", true),
                          boolParam(pid::triggersOn, "Triggers On", false),
                          boolParam(pid::expressionOn, "Expression On", false),
                          floatParam(pid::inputGain, "Input Gain", -24.0f, 24.0f, 0.0f, "dB", 0.1f),
                          boolParam(pid::autoKey, "Auto Key", false),
                          choiceParam(pid::monitor, "Audio Output", {"Silent", "Monitor input", "Preview synth"}, 0),
                          floatParam(pid::previewLevel, "Preview Level", -48.0f, 0.0f, -12.0f, "dB", 0.5f),
                          boolParam(pid::reportLatency, "Report Latency To Host", false));

    auto pitchGroup = std::make_unique<juce::AudioProcessorParameterGroup>("pitch", "Pitch", "|");
    pitchGroup->addChild(
        intParam(pid::noteChannel, "Note Channel", 1, 16, ns.channel),
        choiceParam(pid::root, "Key", keyNames(), ns.root),
        choiceParam(pid::scale, "Scale", scaleChoices(), int(ns.scale)),
        boolParam(pid::keyLock, "Key Lock", ns.keyLock),
        intParam(pid::octave, "Octave Shift", -3, 3, ns.octaveShift),
        choiceParam(pid::bendMode, "Bend Mode", {"Off", "Exact", "Assisted"}, int(ns.bend)),
        intParam(pid::bendRange, "Bend Range", 1, 24, ns.bendRangeSemis),
        floatParam(pid::minConfidence, "Min Confidence", 0.0f, 1.0f, ns.minConfidence, "", 0.01f),
        floatParam(pid::noteGate, "Note Gate", -90.0f, 0.0f, ns.gateDb, "dB", 0.5f),
        floatParam(pid::minNoteMs, "Min Note Length", 0.0f, 250.0f, ns.minNoteMs, "ms", 1.0f, 50.0f),
        floatParam(pid::hysteresis, "Hysteresis", 0.0f, 100.0f, ns.hysteresisCents, "cents", 1.0f),
        boolParam(pid::noteDynVel, "Note Dynamic Velocity", ns.dynamicVelocity),
        intParam(pid::noteFixedVel, "Note Fixed Velocity", 1, 127, ns.fixedVelocity),
        boolParam(pid::chordsOn, "Chords On", ns.chordsOn),
        choiceParam(pid::voicing, "Chord Voicing", voicingChoices(), int(ns.chords.voicing)),
        intParam(pid::inversion, "Chord Inversion", 0, 3, ns.chords.inversion),
        boolParam(pid::rootBass, "Chord Root Bass", ns.chords.includeRootBass));
    static const char* const roman[7] = {"I", "II", "III", "IV", "V", "VI", "VII"};
    for (int d = 0; d < 7; ++d)
        pitchGroup->addChild(choiceParam(pid::degree(d), juce::String("Chord ") + roman[d], qualityChoices(),
                                         int(ns.chords.degree[d])));

    auto trigGroup = std::make_unique<juce::AudioProcessorParameterGroup>("triggers", "Triggers", "|");
    trigGroup->addChild(
        intParam(pid::trigChannel, "Trigger Channel", 1, 16, ts.channel),
        floatParam(pid::trigSensitivity, "Trigger Sensitivity", 0.0f, 1.0f, ts.sensitivity, "", 0.01f),
        floatParam(pid::trigGate, "Trigger Gate", -90.0f, 0.0f, ts.gateDb, "dB", 0.5f),
        floatParam(pid::trigMinInterval, "Retrigger Guard", 10.0f, 500.0f, ts.minIntervalMs, "ms", 1.0f, 80.0f),
        floatParam(pid::trigNoteLength, "Trigger Note Length", 10.0f, 1000.0f, ts.noteLengthMs, "ms", 1.0f, 120.0f),
        boolParam(pid::trigDynVel, "Trigger Dynamic Velocity", ts.dynamicVelocity),
        intParam(pid::trigFixedVel, "Trigger Fixed Velocity", 1, 127, ts.fixedVelocity),
        floatParam(pid::trigMinMatch, "Trigger Min Match", 0.0f, 1.0f, ts.minMatch, "", 0.01f));
    for (int s = 0; s < vox::kMaxTriggerSlots; ++s) {
        trigGroup->addChild(intParam(pid::slotNote(s), "Slot " + juce::String(s + 1) + " Note", 0, 127,
                                     kDefaultSlotNotes[s]),
                            boolParam(pid::slotOn(s), "Slot " + juce::String(s + 1) + " On", true));
    }

    auto exprGroup = std::make_unique<juce::AudioProcessorParameterGroup>("expression", "Expression", "|");
    exprGroup->addChild(
        intParam(pid::exprChannel, "Expression Channel", 1, 16, es.channel),
        boolParam(pid::envOn, "Envelope On", es.env.on),
        intParam(pid::envCC, "Envelope CC", 0, 127, es.env.cc),
        boolParam(pid::vowelOn, "Vowels On", es.a.on),
        intParam(pid::ccA, "Vowel A CC", 0, 127, es.a.cc),
        intParam(pid::ccE, "Vowel E CC", 0, 127, es.e.cc),
        intParam(pid::ccO, "Vowel O CC", 0, 127, es.o.cc),
        floatParam(pid::envAttack, "Envelope Attack", 0.1f, 200.0f, es.envAttackMs, "ms", 0.1f, 10.0f),
        floatParam(pid::envRelease, "Envelope Release", 1.0f, 2000.0f, es.envReleaseMs, "ms", 1.0f, 150.0f),
        floatParam(pid::exprFloor, "Level Floor", -90.0f, -10.0f, es.floorDb, "dB", 0.5f),
        floatParam(pid::exprCeil, "Level Ceiling", -40.0f, 0.0f, es.ceilDb, "dB", 0.5f),
        floatParam(pid::exprSmoothing, "CC Smoothing", 0.0f, 500.0f, es.smoothingMs, "ms", 1.0f, 40.0f));

    auto capGroup = std::make_unique<juce::AudioProcessorParameterGroup>("capture", "Capture", "|");
    capGroup->addChild(boolParam(pid::captureArm, "Capture Armed", true),
                       choiceParam(pid::captureMode, "Capture Mode", {"All", "Pitch", "Chords", "Triggers"}, 0),
                       floatParam(pid::takeGap, "Take Gap", 0.5f, 10.0f, 2.0f, "s", 0.1f, 2.0f),
                       floatParam(pid::capMinNote, "Clean Min Note", 0.0f, 200.0f, 40.0f, "ms", 1.0f));

    layout.add(std::move(engineGroup), std::move(pitchGroup), std::move(trigGroup), std::move(exprGroup),
               std::move(capGroup));
    return layout;
}

VoxCueProcessor::VoxCueProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "VoxCue", createLayout()) {
    for (int s = 0; s < vox::kMaxTriggerSlots; ++s) {
        slotNames[s] = kDefaultSlotNames[s];
        engine.triggers.slots[s].name = kDefaultSlotNames[s];
        engine.triggers.slots[s].note = kDefaultSlotNotes[s];
    }
    cacheParameters();
    drainBuffer.resize(1024);
    captureTimer.fn = [this] { pollCapture(); };
    captureTimer.startTimerHz(20);
}

VoxCueProcessor::~VoxCueProcessor() {
    captureTimer.stopTimer();
    cancelPendingUpdate();
}

void VoxCueProcessor::cacheParameters() {
    auto get = [this](const juce::String& id) {
        P p;
        p.v = apvts.getRawParameterValue(id);
        jassert(p.v != nullptr);
        return p;
    };
    pPitchOn = get(pid::pitchOn); pTriggersOn = get(pid::triggersOn); pExpressionOn = get(pid::expressionOn);
    pInputGain = get(pid::inputGain); pAutoKey = get(pid::autoKey); pMonitor = get(pid::monitor);
    pPreviewLevel = get(pid::previewLevel); pReportLatency = get(pid::reportLatency);
    pCaptureArm = get(pid::captureArm); pCaptureMode = get(pid::captureMode); pTakeGap = get(pid::takeGap);
    pCapMinNote = get(pid::capMinNote);

    pNoteCh = get(pid::noteChannel); pRoot = get(pid::root); pScale = get(pid::scale); pKeyLock = get(pid::keyLock);
    pOctave = get(pid::octave); pBendMode = get(pid::bendMode); pBendRange = get(pid::bendRange);
    pMinConf = get(pid::minConfidence); pNoteGate = get(pid::noteGate); pMinNoteMs = get(pid::minNoteMs);
    pHyst = get(pid::hysteresis); pNoteDynVel = get(pid::noteDynVel); pNoteFixVel = get(pid::noteFixedVel);
    pChordsOn = get(pid::chordsOn); pVoicing = get(pid::voicing); pInversion = get(pid::inversion);
    pRootBass = get(pid::rootBass);
    for (int d = 0; d < 7; ++d) pDegree[d] = get(pid::degree(d));

    pTrigCh = get(pid::trigChannel); pTrigSens = get(pid::trigSensitivity); pTrigGate = get(pid::trigGate);
    pTrigMinInt = get(pid::trigMinInterval); pTrigLen = get(pid::trigNoteLength); pTrigDynVel = get(pid::trigDynVel);
    pTrigFixVel = get(pid::trigFixedVel); pTrigMinMatch = get(pid::trigMinMatch);
    for (int s = 0; s < vox::kMaxTriggerSlots; ++s) {
        pSlotNote[s] = get(pid::slotNote(s));
        pSlotOn[s] = get(pid::slotOn(s));
    }

    pExprCh = get(pid::exprChannel); pEnvOn = get(pid::envOn); pEnvCC = get(pid::envCC); pVowelOn = get(pid::vowelOn);
    pCcA = get(pid::ccA); pCcE = get(pid::ccE); pCcO = get(pid::ccO); pEnvAttack = get(pid::envAttack);
    pEnvRelease = get(pid::envRelease); pFloor = get(pid::exprFloor); pCeil = get(pid::exprCeil);
    pSmoothing = get(pid::exprSmoothing);
}

void VoxCueProcessor::applyParameters() {
    engine.pitchOn = pPitchOn.on();
    engine.triggersOn = pTriggersOn.on();
    engine.expressionOn = pExpressionOn.on();
    engine.inputGainDb = pInputGain.get();
    engine.autoKey = pAutoKey.on();

    auto& n = engine.notes.settings;
    n.channel = juce::jlimit(1, 16, pNoteCh.i());
    if (!engine.autoKey) {   // with auto key the engine drives root/scale itself
        n.root = juce::jlimit(0, 11, pRoot.i());
        n.scale = vox::Scale(juce::jlimit(0, int(vox::Scale::Count) - 1, pScale.i()));
    }
    n.keyLock = pKeyLock.on();
    n.octaveShift = juce::jlimit(-3, 3, pOctave.i());
    n.bend = vox::BendMode(juce::jlimit(0, 2, pBendMode.i()));
    n.bendRangeSemis = juce::jlimit(1, 24, pBendRange.i());
    n.minConfidence = pMinConf.get();
    n.gateDb = pNoteGate.get();
    n.minNoteMs = pMinNoteMs.get();
    n.hysteresisCents = pHyst.get();
    n.dynamicVelocity = pNoteDynVel.on();
    n.fixedVelocity = juce::jlimit(1, 127, pNoteFixVel.i());
    n.chordsOn = pChordsOn.on();
    n.chords.voicing = vox::Voicing(juce::jlimit(0, int(vox::Voicing::Count) - 1, pVoicing.i()));
    n.chords.inversion = juce::jlimit(0, 3, pInversion.i());
    n.chords.includeRootBass = pRootBass.on();
    for (int d = 0; d < 7; ++d)
        n.chords.degree[d] = vox::ChordQuality(juce::jlimit(0, int(vox::ChordQuality::Count) - 1, pDegree[d].i()));

    auto& t = engine.triggers.settings;
    t.channel = juce::jlimit(1, 16, pTrigCh.i());
    t.sensitivity = pTrigSens.get();
    t.gateDb = pTrigGate.get();
    t.minIntervalMs = pTrigMinInt.get();
    t.noteLengthMs = pTrigLen.get();
    t.dynamicVelocity = pTrigDynVel.on();
    t.fixedVelocity = juce::jlimit(1, 127, pTrigFixVel.i());
    t.minMatch = pTrigMinMatch.get();
    for (int s = 0; s < vox::kMaxTriggerSlots; ++s) {
        engine.triggers.slots[s].note = juce::jlimit(0, 127, pSlotNote[s].i());
        engine.triggers.slots[s].enabled = pSlotOn[s].on();
    }

    auto& e = engine.expression.settings;
    e.channel = juce::jlimit(1, 16, pExprCh.i());
    e.env.on = pEnvOn.on();
    e.env.cc = juce::jlimit(0, 127, pEnvCC.i());
    const bool vowels = pVowelOn.on();   // one switch for the three vowel dials (separate switches: next round)
    e.a.on = e.e.on = e.o.on = vowels;
    e.a.cc = juce::jlimit(0, 127, pCcA.i());
    e.e.cc = juce::jlimit(0, 127, pCcE.i());
    e.o.cc = juce::jlimit(0, 127, pCcO.i());
    e.envAttackMs = pEnvAttack.get();
    e.envReleaseMs = pEnvRelease.get();
    e.floorDb = pFloor.get();
    e.ceilDb = std::max(pCeil.get(), e.floorDb + 1.0f);
    e.smoothingMs = pSmoothing.get();
}

void VoxCueProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    const juce::SpinLock::ScopedLockType lock(engineLock);
    const int maxBlock = std::max(1, samplesPerBlock);
    mono.assign(size_t(maxBlock), 0.0f);
    midiOut.clear();
    midiOut.reserve(1024);
    applyParameters();
    engine.prepare(sampleRate, maxBlock);
    lastNoteCh = engine.notes.settings.channel;
    lastTrigCh = engine.triggers.settings.channel;
    lastExprCh = engine.expression.settings.channel;
    lastPitchOn = engine.pitchOn;
    lastTriggersOn = engine.triggersOn;
    wasBypassed = false;
    ui.sampleRate.store(sampleRate);
    const int lat = engine.latencySamples();
    ui.latency.store(lat);
    ui.reportedLatency.store(desiredLatency());
    setLatencySamples(ui.reportedLatency.load());
    synth.prepare(sampleRate);
    synthBuf.assign(size_t(maxBlock), 0.0f);
    lastOutputMode = pMonitor.i();
    panicRequest.store(true);   // clean slate for whatever the instrument was holding
}

void VoxCueProcessor::releaseResources() {
    // No MIDI can be sent from here: the next processBlock starts with a panic instead.
    panicRequest.store(true);
}

bool VoxCueProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto in = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();
    const bool inOk = in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo() || in.isDisabled();
    const bool outOk = out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
    return inOk && outOk;
}

void VoxCueProcessor::appendPanic(juce::MidiBuffer& midi, int a, int b, int c) {
    const int chans[3] = {a, b, c};
    for (int i = 0; i < 3; ++i) {
        const int ch = chans[i];
        bool dup = false;
        for (int j = 0; j < i; ++j) dup = dup || chans[j] == ch;
        if (dup || ch < 1 || ch > 16) continue;
        midi.addEvent(juce::MidiMessage::allNotesOff(ch), 0);
        midi.addEvent(juce::MidiMessage::pitchWheel(ch, 8192), 0);
    }
}

void VoxCueProcessor::emit(const vox::MidiOut& events, juce::MidiBuffer& midi, int numSamples) {
    const int last = std::max(0, numSamples - 1);
    for (const auto& e : events) {
        const int off = juce::jlimit(0, last, e.sampleOffset);
        const auto type = e.status & 0xF0;
        if (type == 0xC0 || type == 0xD0)
            midi.addEvent(juce::MidiMessage(e.status, e.data1), off);
        else
            midi.addEvent(juce::MidiMessage(e.status, e.data1, e.data2), off);

        // Trigger flash: a note-on on the trigger channel while triggers are running.
        if (type == 0x90 && e.data2 > 0 && engine.triggersOn
            && (e.status & 0x0F) == ((engine.triggers.settings.channel - 1) & 0x0F)) {
            ui.fireCount.fetch_add(1);
        }
    }
}

void VoxCueProcessor::publishUiState() {
    ui.levelDb.store(engine.uiLevelDb.load());
    ui.pitch.store(engine.pitchOn ? engine.uiPitch.load() : 0.0f);
    ui.note.store(engine.pitchOn ? engine.uiNote.load() : -1);

    int r = 0; bool minor = false; float c = 0.0f;
    engine.keyDetect.best(r, minor, c);
    ui.keyRoot.store(r); ui.keyMinor.store(minor); ui.keyConfidence.store(c);

    if (engine.expressionOn) {
        const auto v = engine.expression.state();
        ui.env.store(v.level); ui.vowelA.store(v.a); ui.vowelE.store(v.e); ui.vowelO.store(v.o);
        ui.voiced.store(v.voiced);
    } else {
        ui.env.store(0); ui.vowelA.store(0); ui.vowelE.store(0); ui.vowelO.store(0); ui.voiced.store(false);
    }

    ui.trainingSlot.store(engine.triggers.trainingSlot());
    for (int s = 0; s < vox::kMaxTriggerSlots; ++s) ui.examples[size_t(s)].store(engine.triggers.examplesIn(s));
    ui.fireSlot.store(engine.triggers.lastFired());
    ui.fireConfidence.store(engine.triggers.lastConfidence());
}

int VoxCueProcessor::desiredLatency() const { return pReportLatency.on() ? ui.latency.load() : 0; }

void VoxCueProcessor::readTransport(int numSamples) {
    blockBpm = 0.0;
    blockPpq = 0.0;
    blockPlaying = false;
    blockHasPpq = false;
    if (auto* ph = getPlayHead()) {
        if (const auto pos = ph->getPosition()) {
            if (const auto b = pos->getBpm()) blockBpm = *b;
            blockPlaying = pos->getIsPlaying();
            if (const auto q = pos->getPpqPosition()) {
                blockPpq = *q;
                blockHasPpq = blockPlaying;
            }
        }
    }
    ui.hostBpm.store(blockBpm);
    ui.hostPlaying.store(blockPlaying);
    if (blockPlaying != lastHostPlaying) {
        capture::Event e;
        e.samplePos = audioClock.load(std::memory_order_relaxed);
        e.bpm = blockBpm;
        e.ppq = blockPpq;
        e.flags = uint8_t(capture::Event::transport | (blockPlaying ? capture::Event::hostPlaying : 0)
                          | (blockHasPpq ? capture::Event::hasPpq : 0));
        captureFifo.push(e);
        lastHostPlaying = blockPlaying;
    }
    juce::ignoreUnused(numSamples);
}

void VoxCueProcessor::pushCapture(const juce::MidiBuffer& midi, int numSamples) {
    const juce::int64 start = audioClock.load(std::memory_order_relaxed);
    const double sr = ui.sampleRate.load();
    for (const auto meta : midi) {
        if (meta.numBytes != 3) continue;
        const auto* d = meta.data;
        const int type = d[0] & 0xF0;
        if (type != 0x80 && type != 0x90 && type != 0xB0 && type != 0xE0) continue;
        capture::Event e;
        e.samplePos = start + meta.samplePosition;
        e.bpm = blockBpm;
        e.ppq = blockPpq + (blockBpm > 0.0 ? double(meta.samplePosition) / sr * blockBpm / 60.0 : 0.0);
        e.status = d[0];
        e.data1 = d[1];
        e.data2 = d[2];
        e.flags = uint8_t((blockPlaying ? capture::Event::hostPlaying : 0) | (blockHasPpq ? capture::Event::hasPpq : 0));
        captureFifo.push(e);
    }
    audioClock.store(start + numSamples, std::memory_order_relaxed);
}

void VoxCueProcessor::renderOutput(juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi, int n) {
    // Audio output: silent (default), monitor the (gain-adjusted) mono input, or the preview synth.
    const int mode = juce::jlimit(0, 2, pMonitor.i());
    const int numOut = getTotalNumOutputChannels();
    if (mode == 2 && lastOutputMode != 2) synth.reset();
    lastOutputMode = mode;
    if (mode == 2) {
        if (int(synthBuf.size()) < n) synthBuf.resize(size_t(n));
        std::fill(synthBuf.begin(), synthBuf.begin() + n, 0.0f);
        synth.setTriggerChannel(engine.triggers.settings.channel);
        synth.setBendRange(engine.notes.settings.bendRangeSemis);
        synth.render(midi, synthBuf.data(), n);
        const float level = juce::Decibels::decibelsToGain(pPreviewLevel.get(), -48.0f);
        for (int ch = 0; ch < numOut; ++ch) {
            float* dst = buffer.getWritePointer(ch);
            for (int i = 0; i < n; ++i) dst[i] = synthBuf[size_t(i)] * level;
        }
        return;
    }
    const float gain = juce::Decibels::decibelsToGain(pInputGain.get());
    for (int ch = 0; ch < numOut; ++ch) {
        float* dst = buffer.getWritePointer(ch);
        if (mode == 1)
            for (int i = 0; i < n; ++i) dst[i] = mono[size_t(i)] * gain;
        else
            juce::FloatVectorOperations::clear(dst, n);
    }
}

void VoxCueProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int numIn = getTotalNumInputChannels();
    midi.clear();   // NEEDS_MIDI_INPUT is off; never pass anything through
    readTransport(n);

    // Mix input to mono (preallocated; only grows if the host breaks its block-size promise).
    if (int(mono.size()) < n) mono.resize(size_t(n));
    std::fill(mono.begin(), mono.begin() + n, 0.0f);
    if (numIn > 0) {
        const float g = 1.0f / float(numIn);
        for (int ch = 0; ch < numIn; ++ch) {
            const float* src = buffer.getReadPointer(ch);
            for (int i = 0; i < n; ++i) mono[size_t(i)] += src[i] * g;
        }
    }

    const juce::SpinLock::ScopedTryLockType lock(engineLock);
    if (lock.isLocked()) {
        wasBypassed = false;
        midiOut.clear();

        if (panicRequest.exchange(false)) {
            engine.allNotesOff(midiOut, 0);
            appendPanic(midi, lastNoteCh, lastTrigCh, lastExprCh);
        }

        // Turn off sounding notes on the OLD channels before channels / modes change.
        const bool newPitchOn = pPitchOn.on(), newTrigOn = pTriggersOn.on();
        if (juce::jlimit(1, 16, pNoteCh.i()) != lastNoteCh || (lastPitchOn && !newPitchOn))
            engine.notes.allNotesOff(midiOut, 0);
        if (juce::jlimit(1, 16, pTrigCh.i()) != lastTrigCh || (lastTriggersOn && !newTrigOn))
            engine.triggers.allNotesOff(midiOut, 0);

        // GUI requests (training must be armed from the audio thread).
        const int arm = armRequest.exchange(-2);
        if (arm != -2) engine.triggers.armTraining(arm >= 0 && arm < vox::kMaxTriggerSlots ? arm : -1);
        const int clr = clearRequest.exchange(-1);
        if (clr >= 0 && clr < vox::kMaxTriggerSlots) engine.triggers.clearSlot(clr);

        applyParameters();
        lastNoteCh = engine.notes.settings.channel;
        lastTrigCh = engine.triggers.settings.channel;
        lastExprCh = engine.expression.settings.channel;
        lastPitchOn = engine.pitchOn;
        lastTriggersOn = engine.triggersOn;

        engine.process(mono.data(), n, midiOut);
        emit(midiOut, midi, n);
        publishUiState();

        ui.latency.store(engine.latencySamples());
    }

    // Latency is only reported when asked for: FL Studio would otherwise delay-compensate the whole
    // project by the analysis window, which hurts live playing. MIDI is already emitted as early as possible.
    const int want = desiredLatency();
    if (want != ui.reportedLatency.load()) {
        ui.reportedLatency.store(want);
        triggerAsyncUpdate();
    }

    renderOutput(buffer, midi, n);
    pushCapture(midi, n);
}

void VoxCueProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    midi.clear();
    if (!wasBypassed) {
        wasBypassed = true;
        const juce::SpinLock::ScopedTryLockType lock(engineLock);
        if (lock.isLocked()) {
            midiOut.clear();
            engine.allNotesOff(midiOut, 0);
            emit(midiOut, midi, buffer.getNumSamples());
        }
        appendPanic(midi, lastNoteCh, lastTrigCh, lastExprCh);
        synth.reset();
    }
    readTransport(buffer.getNumSamples());
    pushCapture(midi, buffer.getNumSamples());
    // Bypassed: let the input through untouched (standard effect-bypass behaviour).
    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear(ch, 0, buffer.getNumSamples());
}

void VoxCueProcessor::handleAsyncUpdate() { setLatencySamples(ui.reportedLatency.load()); }

juce::String VoxCueProcessor::getSlotName(int slot) const {
    if (slot < 0 || slot >= vox::kMaxTriggerSlots) return {};
    const juce::ScopedLock sl(namesLock);
    return slotNames[slot];
}

void VoxCueProcessor::setSlotName(int slot, const juce::String& name) {
    if (slot < 0 || slot >= vox::kMaxTriggerSlots) return;
    const juce::ScopedLock sl(namesLock);
    slotNames[slot] = name.substring(0, 24);
}

void VoxCueProcessor::getStateInformation(juce::MemoryBlock& destData) {
    if (auto xml = createStateXml()) copyXmlToBinary(*xml, destData);
}

void VoxCueProcessor::setStateInformation(const void* data, int sizeInBytes) {
    if (auto xml = getXmlFromBinary(data, sizeInBytes)) applyStateXml(*xml);
}

std::unique_ptr<juce::XmlElement> VoxCueProcessor::createStateXml() {
    auto state = apvts.copyState();
    juce::ValueTree trig("Triggers");
    {
        const juce::ScopedLock sl(namesLock);
        const juce::SpinLock::ScopedLockType lock(engineLock);   // briefly pauses audio-thread engine work
        for (int s = 0; s < vox::kMaxTriggerSlots; ++s)
            engine.triggers.slots[s].name = slotNames[s].toStdString();
        trig.setProperty("data", juce::String(engine.triggers.serialize()), nullptr);
        for (int s = 0; s < vox::kMaxTriggerSlots; ++s)
            trig.setProperty("name" + juce::String(s + 1), slotNames[s], nullptr);
    }
    state.removeChild(state.getChildWithName("Triggers"), nullptr);
    state.appendChild(trig, nullptr);
    return state.createXml();
}

bool VoxCueProcessor::applyStateXml(const juce::XmlElement& xml) {
    if (!xml.hasTagName(apvts.state.getType())) return false;
    auto state = juce::ValueTree::fromXml(xml);
    auto trig = state.getChildWithName("Triggers");
    state.removeChild(trig, nullptr);
    apvts.replaceState(state);

    if (trig.isValid()) {
        const juce::ScopedLock sl(namesLock);
        const juce::SpinLock::ScopedLockType lock(engineLock);
        const auto blob = trig.getProperty("data").toString().toStdString();
        if (!blob.empty() && engine.triggers.deserialize(blob)) {
            for (int s = 0; s < vox::kMaxTriggerSlots; ++s)
                slotNames[s] = juce::String(engine.triggers.slots[s].name);
        } else if (blob.empty() && trig.hasProperty("data")) {
            // explicitly empty training (e.g. a factory profile): forget all examples
            for (int s = 0; s < vox::kMaxTriggerSlots; ++s) engine.triggers.clearSlot(s);
        }
        for (int s = 0; s < vox::kMaxTriggerSlots; ++s) {
            const auto key = juce::Identifier("name" + juce::String(s + 1));
            if (trig.hasProperty(key)) slotNames[s] = trig.getProperty(key).toString();
            engine.triggers.slots[s].name = slotNames[s].toStdString();
        }
    }
    panicRequest.store(true);
    return true;
}

//==============================================================================
// Profiles
namespace {
constexpr const char* kProfileProp = "profileName";
}

juce::String VoxCueProcessor::getProfileName() const {
    return apvts.state.getProperty(kProfileProp).toString();
}

void VoxCueProcessor::setProfileName(const juce::String& name) {
    apvts.state.setProperty(kProfileProp, name, nullptr);
}

bool VoxCueProcessor::loadProfile(const juce::String& name, juce::String* error) {
    auto xml = profiles.load(name, error);
    if (xml == nullptr) return false;
    if (!applyStateXml(*xml)) {
        if (error != nullptr) *error = "The profile does not contain VoxCue settings.";
        return false;
    }
    setProfileName(ProfileManager::sanitise(name));
    return true;
}

bool VoxCueProcessor::saveProfile(const juce::String& name, juce::String* error) {
    const auto clean = ProfileManager::sanitise(name);
    setProfileName(clean);
    auto xml = createStateXml();
    return xml != nullptr && profiles.save(clean, *xml, error);
}

void VoxCueProcessor::ensureFactoryProfiles(bool force) {
    if (factoryChecked && !force) return;
    factoryChecked = true;
    profiles.installFactoryProfiles([this] { return makeFactoryProfiles(); }, force);
}

std::vector<ProfileManager::Factory> VoxCueProcessor::makeFactoryProfiles() const {
    using Overrides = std::vector<std::pair<juce::String, float>>;
    auto make = [this](const juce::String& name, const Overrides& overrides,
                       std::initializer_list<const char*> slotNamesList) {
        // Every parameter at its default, then the profile's overrides.
        auto xml = std::make_unique<juce::XmlElement>(apvts.state.getType().toString());
        xml->setAttribute(kProfileProp, name);
        for (auto* p : getParameters()) {
            auto* rp = dynamic_cast<juce::RangedAudioParameter*>(p);
            if (rp == nullptr) continue;
            float v = rp->convertFrom0to1(rp->getDefaultValue());
            for (const auto& o : overrides)
                if (rp->getParameterID() == o.first) v = o.second;
            auto* e = xml->createNewChildElement("PARAM");
            e->setAttribute("id", rp->getParameterID());
            e->setAttribute("value", double(v));
        }
        auto* trig = xml->createNewChildElement("Triggers");
        trig->setAttribute("data", "");   // empty training
        int s = 0;
        for (const auto* n : slotNamesList) trig->setAttribute("name" + juce::String(++s), n);
        for (; s < vox::kMaxTriggerSlots; ++s) trig->setAttribute("name" + juce::String(s + 1), kDefaultSlotNames[s]);
        ProfileManager::Factory f;
        f.name = name;
        f.state = std::move(xml);
        return f;
    };

    std::vector<ProfileManager::Factory> out;
    out.push_back(make("Beatbox Kit",
                       {{pid::pitchOn, 0.0f}, {pid::triggersOn, 1.0f}, {pid::expressionOn, 0.0f},
                        {pid::slotNote(0), 36.0f}, {pid::slotNote(1), 38.0f}, {pid::slotNote(2), 42.0f},
                        {pid::slotNote(3), 46.0f}, {pid::slotOn(4), 0.0f}, {pid::slotOn(5), 0.0f}, {pid::slotOn(6), 0.0f},
                        {pid::slotOn(7), 0.0f},
                        {pid::captureMode, 3.0f}},
                       {"Kick", "Snare", "Hat", "Open Hat"}));
    out.push_back(make(juce::String::fromUTF8("Melody \xe2\x80\x93 Major Key"),
                       {{pid::pitchOn, 1.0f}, {pid::triggersOn, 0.0f}, {pid::root, 0.0f},
                        {pid::scale, float(int(vox::Scale::Major))}, {pid::keyLock, 1.0f}, {pid::autoKey, 0.0f},
                        {pid::bendMode, 0.0f}, {pid::chordsOn, 0.0f}, {pid::captureMode, 1.0f}},
                       {}));
    out.push_back(make(juce::String::fromUTF8("Bass \xe2\x80\x93 Octave Down"),
                       {{pid::pitchOn, 1.0f}, {pid::triggersOn, 0.0f}, {pid::octave, -1.0f}, {pid::root, 9.0f},
                        {pid::scale, float(int(vox::Scale::NaturalMinor))}, {pid::keyLock, 1.0f},
                        {pid::autoKey, 0.0f}, {pid::chordsOn, 0.0f}, {pid::hysteresis, 55.0f},
                        {pid::captureMode, 1.0f}},
                       {}));
    return out;
}

//==============================================================================
// Capture (message thread)
void VoxCueProcessor::pollCapture() {
    capture::Settings s;
    s.armed = pCaptureArm.on();
    const int mode = juce::jlimit(0, 3, pCaptureMode.i());
    s.capturePitch = mode == 0 || mode == 1;
    s.captureChords = mode == 0 || mode == 2;
    s.captureTriggers = mode == 0 || mode == 3;
    s.pitchChannel = juce::jlimit(1, 16, pNoteCh.i());
    s.chordChannel = s.pitchChannel;   // chords currently share the note channel
    s.triggerChannel = juce::jlimit(1, 16, pTrigCh.i());
    s.takeGapSec = double(pTakeGap.get());
    s.clean.minNoteMs = double(pCapMinNote.get());
    if (pAutoKey.on() && ui.keyConfidence.load() > 0.0f) {
        s.userRoot = ui.keyRoot.load();
        s.userMinor = ui.keyMinor.load();
    } else {
        s.userRoot = juce::jlimit(0, 11, pRoot.i());
        s.userMinor = scaleIsMinor(pScale.i());
    }
    capture.setSampleRate(ui.sampleRate.load());
    capture.setSettings(s);

    for (;;) {
        const int got = captureFifo.pop(drainBuffer.data(), int(drainBuffer.size()));
        for (int i = 0; i < got; ++i) capture.handle(drainBuffer[size_t(i)]);
        if (got < int(drainBuffer.size())) break;
    }
    capture.update(audioClock.load());
    ui.captureDropped.store(captureFifo.dropped());
}

juce::AudioProcessorEditor* VoxCueProcessor::createEditor() { return new VoxCueEditor(*this); }

} // namespace voxcue

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new voxcue::VoxCueProcessor(); }
