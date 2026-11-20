#pragma once

#include <array>
#include <atomic>
#include <functional>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include "vox/Calibration.h"
#include "vox/Engine.h"
#include "ParamIDs.h"
#include "PluginLogic.h"
#include "MidiCapture.h"
#include "PreviewSynth.h"
#include "Profiles.h"

namespace voxcue {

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

    // ---- Key (F16-F20), message thread ----
    // Sing in notes: the collector is atomic, so start/stop are safe from here. apply runs
    // Engine::applyCollectedNotes() on the audio thread; the resulting key is then copied into the
    // root/scale/customMask parameters by the processor's timer (ui.collectApplied counts results).
    void startCollecting() { engine.collector.start(); }
    void stopCollecting() { engine.collector.stop(); }
    bool isCollecting() const { return engine.collector.isActive(); }
    void collectorSuggestion(int& root, vox::Scale& scale, int& distance) const {
        engine.collector.suggestion(root, scale, distance);
    }
    void requestApplyCollected() { applyCollectedRequest.store(true); }
    void requestRedetectKey() { engine.redetectKey(); }
    // Toggle a pitch class of the custom scale (switches the scale to Custom).
    void toggleCustomNote(int pitchClass);

    // ---- Expression MAP / MIDI learn (F44): thread-safe ----
    void requestDialLearn(int dial) { engine.expression.requestLearn(dial); }
    int learningDial() const { return engine.expression.learningDial(); }

    // ---- Calibration (F45), message thread. The calibrator runs on the audio thread on the raw
    // (pre-gain) input; begin/cancel/progress are atomic.
    void startCalibration() { calibrator.begin(); }
    void cancelCalibration() { calibrator.cancel(); }
    vox::CalPhase calibrationPhase() const { return calibrator.phase(); }
    float calibrationProgress() const { return calibrator.progress(); }
    float calibrationPhaseProgress() const { return calibrator.phaseProgress(); }
    vox::CalibrationResult calibrationResult() const { return calibrator.result(); }   // valid when Done
    // Writes gain / gates / level range, and the trigger sensitivity when the voice step found enough events.
    void applyCalibration(const vox::CalibrationResult& r);

    // Sets a parameter from the message thread (as a host-visible gesture).
    void setParam(const juce::String& id, float value);
    float param(const juce::String& id) const;

    // Slot names live in the processor (message thread), copied into the engine under the state lock.
    juce::String getSlotName(int slot) const;
    void setSlotName(int slot, const juce::String& name);

    // ---- audio -> GUI read-only state ----
    struct UiState {
        std::atomic<float> levelDb{-120.0f};
        std::atomic<float> pitch{0.0f};       // fractional MIDI pitch (0 = unvoiced)
        std::atomic<int> note{-1};
        std::atomic<int> keyRoot{0};          // auto key: best candidate (or the locked key)
        std::atomic<bool> keyMinor{false};
        std::atomic<int> keyScale{1};         // int(vox::Scale)
        std::atomic<float> keyConfidence{0.0f};
        std::atomic<bool> keyLocked{false};
        std::atomic<int> keyNotes{0};         // distinct pitch classes heard while listening
        std::atomic<int> collectedMask{0};    // sing in notes
        std::atomic<int> collectApplied{0};   // bumped after each apply request (ok or not)
        std::atomic<bool> collectAppliedOk{false};
        std::array<std::atomic<int>, vox::kMaxTriggerSlots> confusedWith{};
        std::array<std::atomic<float>, vox::kMaxTriggerSlots> consistency{}, confusion{};
        std::array<std::atomic<bool>, vox::kMaxTriggerSlots> needsRetrain{};
        std::atomic<int> examplesThisPass{0};
        std::atomic<int> pitchLatency{0}, triggerLatency{0};
        std::atomic<float> env{0}, vowelA{0}, vowelE{0}, vowelO{0};
        std::atomic<bool> voiced{false};
        std::atomic<int> trainingSlot{-1};
        std::array<std::atomic<int>, vox::kMaxTriggerSlots> examples{};
        std::atomic<int> fireCount{0};
        std::atomic<int> fireSlot{-1};
        std::atomic<int> sungSuppressed{0};   // onsets ignored by "Ignore sung notes" since prepare
        std::atomic<int> rangeStickinessApplied{0};   // bumped when a voice-range change set Stickiness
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
    void messageTick();                  // message-thread timer: capture + parameter sync
    void syncKeyParams();                // auto-key lock / sing-in result -> root/scale/customMask params
    void syncChordPreset();
    void syncVoiceRange();               // voice range change -> range default stickiness (if untouched)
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
    std::atomic<bool> applyCollectedRequest{false};
    // Audio thread: key written by applyCollectedNotes(), used instead of the root/scale/customMask/autoKey
    // parameters until the message thread has copied it into them (or ~2 s passed).
    struct KeyOverride { bool active = false; int root = 0; int scale = 0; int mask = 0; double secondsLeft = 0.0; };
    KeyOverride keyOverride;
    std::atomic<int> appliedRoot{0}, appliedScale{0}, appliedMask{0};
    int collectAppliedSeen = 0;
    vox::Calibrator calibrator;
    logic::ChordPresetSync chordSync;
    std::atomic<bool> chordSyncReset{true};
    std::atomic<bool> rangeSyncReset{true};
    int lastRangeSeen = 0;   // message thread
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
    P pAutoKeyThresh, pCapLatComp;
    P pVoiceRange, pGlide, pScoop, pIgnoreSung;
    P pNoteCh, pRoot, pScale, pCustomMask, pKeyLock, pOctave, pBendMode, pBendTarget, pBendRange, pMinConf,
      pNoteGate, pMinNoteMs, pHyst, pStickiness, pPitchAdvanced, pOnsetMs, pNoteDynVel, pNoteFixVel, pChordsOn,
      pVoicing, pInversion, pRootBass, pChordPreset, pChordFollow, pChordOctave, pChordCh, pChordMelody;
    P pDegree[7];
    P pTrigCh, pTrigSens, pTrigGate, pTrigMinInt, pTrigLen, pTrigDynVel, pTrigFixVel, pTrigMinMatch, pTrigWindow,
      pTrigPerPass;
    P pSlotNote[vox::kMaxTriggerSlots], pSlotOn[vox::kMaxTriggerSlots], pSlotDynVel[vox::kMaxTriggerSlots],
      pSlotVel[vox::kMaxTriggerSlots];
    P pExprCh, pDialOn[vox::kNumDials], pDialCC[vox::kNumDials], pDialMin[vox::kNumDials], pDialMax[vox::kNumDials],
      pEnvAttack, pEnvRelease, pFloor, pCeil, pSmoothing;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(VoxCueProcessor)
};

} // namespace voxcue
