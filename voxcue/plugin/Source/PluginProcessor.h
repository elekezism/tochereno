#pragma once

#include <array>
#include <atomic>
#include <functional>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include "vox/Engine.h"
#include "MidiCapture.h"
#include "PreviewSynth.h"
#include "Profiles.h"

namespace voxcue {

// Parameter IDs (shared by processor and editor).
namespace pid {
// Engine
inline constexpr const char* pitchOn = "pitchOn";
inline constexpr const char* triggersOn = "triggersOn";
inline constexpr const char* expressionOn = "expressionOn";
inline constexpr const char* inputGain = "inputGain";
inline constexpr const char* autoKey = "autoKey";
inline constexpr const char* monitor = "monitor";             // Silent / Monitor input / Preview synth
inline constexpr const char* previewLevel = "previewLevel";
inline constexpr const char* reportLatency = "reportLatency";
// Capture
inline constexpr const char* captureArm = "captureArm";
inline constexpr const char* captureMode = "captureMode";     // All / Pitch / Chords / Triggers
inline constexpr const char* takeGap = "takeGap";
inline constexpr const char* capMinNote = "capMinNote";
// Notes
inline constexpr const char* noteChannel = "noteChannel";
inline constexpr const char* root = "root";
inline constexpr const char* scale = "scale";
inline constexpr const char* keyLock = "keyLock";
inline constexpr const char* octave = "octave";
inline constexpr const char* bendMode = "bendMode";
inline constexpr const char* bendRange = "bendRange";
inline constexpr const char* minConfidence = "minConfidence";
inline constexpr const char* noteGate = "noteGate";
inline constexpr const char* minNoteMs = "minNoteMs";
inline constexpr const char* hysteresis = "hysteresis";
inline constexpr const char* noteDynVel = "noteDynVel";
inline constexpr const char* noteFixedVel = "noteFixedVel";
inline constexpr const char* chordsOn = "chordsOn";
inline constexpr const char* voicing = "voicing";
inline constexpr const char* inversion = "inversion";
inline constexpr const char* rootBass = "rootBass";
inline juce::String degree(int i) { return "chordDeg" + juce::String(i + 1); }
// Triggers
inline constexpr const char* trigChannel = "trigChannel";
inline constexpr const char* trigSensitivity = "trigSensitivity";
inline constexpr const char* trigGate = "trigGate";
inline constexpr const char* trigMinInterval = "trigMinInterval";
inline constexpr const char* trigNoteLength = "trigNoteLength";
inline constexpr const char* trigDynVel = "trigDynVel";
inline constexpr const char* trigFixedVel = "trigFixedVel";
inline constexpr const char* trigMinMatch = "trigMinMatch";
inline juce::String slotNote(int i) { return "slot" + juce::String(i + 1) + "Note"; }
inline juce::String slotOn(int i) { return "slot" + juce::String(i + 1) + "On"; }
// Expression
inline constexpr const char* exprChannel = "exprChannel";
inline constexpr const char* envOn = "envOn";
inline constexpr const char* envCC = "envCC";
inline constexpr const char* vowelOn = "vowelOn";
inline constexpr const char* ccA = "ccA";
inline constexpr const char* ccE = "ccE";
inline constexpr const char* ccO = "ccO";
inline constexpr const char* envAttack = "envAttack";
inline constexpr const char* envRelease = "envRelease";
inline constexpr const char* exprFloor = "exprFloor";
inline constexpr const char* exprCeil = "exprCeil";
inline constexpr const char* exprSmoothing = "exprSmoothing";
} // namespace pid

juce::StringArray keyNames();      // C, C#, ... B
bool scaleIsMinor(int scaleIndex);   // has a minor third and no major third
juce::String midiNoteName(int note); // FL Studio convention: MIDI 60 = "C5"

class VoxCueProcessor final : public juce::AudioProcessor, private juce::AsyncUpdater {
public:
    VoxCueProcessor();
    ~VoxCueProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    using AudioProcessor::processBlockBypassed;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "VoxCue"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return "Default"; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // Full plugin state (parameters + trigger training + names) as XML; used by host state and profiles.
    std::unique_ptr<juce::XmlElement> createStateXml();
    bool applyStateXml(const juce::XmlElement& xml);

    // ---- Profiles (F03), message thread ----
    ProfileManager& getProfiles() { return profiles; }
    void ensureFactoryProfiles(bool force = false);
    std::vector<ProfileManager::Factory> makeFactoryProfiles() const;
    juce::String getProfileName() const;
    bool loadProfile(const juce::String& name, juce::String* error = nullptr);
    bool saveProfile(const juce::String& name, juce::String* error = nullptr);   // also makes it current
    void setProfileName(const juce::String& name);

    // ---- MIDI capture (F07-F11), message thread ----
    capture::MidiCapture& getCapture() { return capture; }
    juce::int64 captureClock() const { return audioClock.load(); }
    void pollCapture();   // drains the audio FIFO; runs from an internal timer (also when no editor is open)

    juce::AudioProcessorValueTreeState apvts;
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    // ---- GUI -> audio thread requests (lock-free) ----
    void requestArmTraining(int slot) { armRequest.store(slot); }   // -1 disarms
    void requestClearSlot(int slot) { clearRequest.store(slot); }
    void requestPanic() { panicRequest.store(true); }

    // Slot names live in the processor (message thread), copied into the engine under the state lock.
    juce::String getSlotName(int slot) const;
    void setSlotName(int slot, const juce::String& name);

    // ---- audio -> GUI read-only state ----
    struct UiState {
        std::atomic<float> levelDb{-120.0f};
        std::atomic<float> pitch{0.0f};       // fractional MIDI pitch (0 = unvoiced)
        std::atomic<int> note{-1};
        std::atomic<int> keyRoot{0};
        std::atomic<bool> keyMinor{false};
        std::atomic<float> keyConfidence{0.0f};
        std::atomic<float> env{0}, vowelA{0}, vowelE{0}, vowelO{0};
        std::atomic<bool> voiced{false};
        std::atomic<int> trainingSlot{-1};
        std::array<std::atomic<int>, vox::kMaxTriggerSlots> examples{};
        std::atomic<int> fireCount{0};
        std::atomic<int> fireSlot{-1};
        std::atomic<float> fireConfidence{0.0f};
        std::atomic<int> latency{0};          // analysis latency of the engine
        std::atomic<int> reportedLatency{0};  // what the host was told (0 unless "Report latency" is on)
        std::atomic<double> hostBpm{0.0};
        std::atomic<bool> hostPlaying{false};
        std::atomic<int> captureDropped{0};
        std::atomic<double> sampleRate{48000.0};
    } ui;

private:
    void handleAsyncUpdate() override;   // pushes latency changes to the host
    void cacheParameters();
    void applyParameters();              // audio thread: params -> engine settings (no allocation)
    void appendPanic(juce::MidiBuffer& midi, int channelA, int channelB, int channelC);
    void emit(const vox::MidiOut& events, juce::MidiBuffer& midi, int numSamples);
    void publishUiState();
    void readTransport(int numSamples);
    void pushCapture(const juce::MidiBuffer& midi, int numSamples);
    void renderOutput(juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi, int numSamples);
    int desiredLatency() const;

    vox::Engine engine;
    vox::MidiOut midiOut;
    std::vector<float> mono;

    juce::SpinLock engineLock;   // held by audio thread while processing; by message thread for state I/O
    juce::String slotNames[vox::kMaxTriggerSlots];
    juce::CriticalSection namesLock;   // message-thread access to slotNames

    std::atomic<int> armRequest{-2};   // -2 = no request
    std::atomic<int> clearRequest{-1};
    std::atomic<bool> panicRequest{false};
    bool wasBypassed = false;
    int lastNoteCh = 1, lastTrigCh = 10, lastExprCh = 1;
    bool lastPitchOn = true, lastTriggersOn = false;
    int lastFiredSeen = -1;
    float lastConfSeen = -1.0f;

    // capture: audio thread side
    capture::EventFifo captureFifo{8192};
    std::atomic<juce::int64> audioClock{0};   // samples processed so far (capture time base)
    double blockBpm = 0.0, blockPpq = 0.0;
    bool blockPlaying = false, blockHasPpq = false, lastHostPlaying = false;
    // capture: message thread side
    capture::MidiCapture capture;
    std::vector<capture::Event> drainBuffer;
    struct CaptureTimer final : juce::Timer {
        std::function<void()> fn;
        void timerCallback() override { if (fn) fn(); }
    } captureTimer;

    PreviewSynth synth;
    std::vector<float> synthBuf;
    int lastOutputMode = 0;

    ProfileManager profiles;
    bool factoryChecked = false;

    struct P {
        std::atomic<float>* v = nullptr;
        float get() const { return v->load(std::memory_order_relaxed); }
        bool on() const { return get() >= 0.5f; }
        int i() const { return juce::roundToInt(get()); }
    };
    P pPitchOn, pTriggersOn, pExpressionOn, pInputGain, pAutoKey, pMonitor, pPreviewLevel, pReportLatency;
    P pCaptureArm, pCaptureMode, pTakeGap, pCapMinNote;
    P pNoteCh, pRoot, pScale, pKeyLock, pOctave, pBendMode, pBendRange, pMinConf, pNoteGate, pMinNoteMs,
      pHyst, pNoteDynVel, pNoteFixVel, pChordsOn, pVoicing, pInversion, pRootBass;
    P pDegree[7];
    P pTrigCh, pTrigSens, pTrigGate, pTrigMinInt, pTrigLen, pTrigDynVel, pTrigFixVel, pTrigMinMatch;
    P pSlotNote[vox::kMaxTriggerSlots], pSlotOn[vox::kMaxTriggerSlots];
    P pExprCh, pEnvOn, pEnvCC, pVowelOn, pCcA, pCcE, pCcO, pEnvAttack, pEnvRelease, pFloor, pCeil, pSmoothing;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(VoxCueProcessor)
};

} // namespace voxcue
