#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "Midi.h"
#include "PitchTracker.h"

namespace vox {

// Few-shot percussive "mouth sound" triggers: onset detection + short-window features + nearest-neighbour classifier.
constexpr int kMaxTriggerSlots = 8;
constexpr int kMaxTriggerExamples = 32;          // total examples kept per slot
constexpr float kTriggerWindowMinMs = 8.0f;      // allowed TriggerSettings::windowMs range
constexpr float kTriggerWindowMaxMs = 25.0f;
constexpr float kTriggerDefaultWindowMs = 12.0f;   // see Triggers.cpp header for the accuracy-vs-window measurements
constexpr float kTriggerLegacyWindowMs = 19.3f;  // window of examples stored by format version 1

struct TriggerSlot {
    std::string name = "Slot";
    int note = 36;                 // MIDI note sent when recognised
    bool enabled = true;
    // Velocity (F38). Dynamic velocity is used only when BOTH this flag and TriggerSettings::dynamicVelocity
    // (the global master switch) are true; otherwise the note is sent at fixedVelocity.
    bool dynamicVelocity = true;
    int fixedVelocity = 110;       // 1..127; 0 = use TriggerSettings::fixedVelocity
    // Feature window (TriggerSettings::windowMs) the examples were recorded with. Features depend on the window
    // length, so examples are only used while |trainedWindowMs - windowMs| <= 0.25 ms (see needsRetrain()).
    // Set automatically when an example is recorded; 0 = no examples yet.
    float trainedWindowMs = 0.0f;
    std::vector<std::vector<float>> examples;  // training feature vectors
};

struct TriggerSettings {
    int channel = 10;
    // 0..1. Higher = lower onset threshold (responds to subtler sounds) AND wider velocity mapping (more nuance);
    // lower = higher onset threshold AND compressed velocity (more consistent). See Triggers.cpp for the mapping.
    float sensitivity = 0.5f;
    float gateDb = -45.0f;         // ignore onsets quieter than this
    float minIntervalMs = 60.0f;   // retrigger guard
    float noteLengthMs = 80.0f;    // note-off after this time
    bool dynamicVelocity = true;   // global master switch (see TriggerSlot::dynamicVelocity)
    int fixedVelocity = 110;       // fallback for slots whose fixedVelocity is 0
    float minMatch = 0.3f;         // 0..1; below this similarity → no trigger (0 = always fire best slot)
    // Onset → decision time in ms (= latencySamples()), clamped to [8, 25]. The analysed window is 2 ms of
    // pre-onset audio plus this. Changing it makes slots trained at another window need retraining.
    float windowMs = kTriggerDefaultWindowMs;
    int examplesPerPass = 12;      // armTraining() records this many examples, then disarms automatically
    // Ignore sung syllables (round 4). While the input is (or was within the last kSungHoldMs) a stable sung tone
    // (pitch tracker: confident, 70..1100 Hz, steady pitch and level for ~120 ms), onsets are ignored unless they
    // are a clear percussive transient (abrupt high-frequency burst well above the voice level). See Triggers.cpp
    // for the rule and its measurements. Never applies while training.
    bool ignoreSung = true;
};

class TriggerEngine {
public:
    TriggerEngine(); ~TriggerEngine();
    TriggerEngine(const TriggerEngine&) = delete; TriggerEngine& operator=(const TriggerEngine&) = delete;

    void prepare(double sampleRate, int maxBlockSize);
    void reset();
    TriggerSettings settings;
    TriggerSlot slots[kMaxTriggerSlots];

    // Training: while armed, each detected onset is added as an example to `slot` instead of firing.
    // A pass records up to settings.examplesPerPass examples (and never more than kMaxTriggerExamples in total),
    // then disarms by itself. If the slot's existing examples were recorded at another window length they are
    // discarded when the first new example arrives. Thread-safe (atomic).
    void armTraining(int slot);        // -1 disarms
    int  trainingSlot() const;
    int  examplesThisPass() const;     // examples recorded since the last armTraining()
    int  examplesIn(int slot) const;
    void clearSlot(int slot);
    bool needsRetrain(int slot) const; // has examples, but recorded at a different windowMs (slot is ignored)

    // Training feedback (F35/F40). Recomputed on the audio thread only when the training data, the enabled
    // flags or the window change; these getters just read atomics (safe from the UI thread).
    float consistency(int slot) const;      // 0..1, how tightly the slot's examples cluster (0 if < 2 examples)
    float confusion(int a, int b) const;    // 0..1, how likely a and b are mistaken for each other (symmetric)
    int   mostConfusedWith(int slot) const; // other enabled, trained slot with the highest confusion; -1 if none

    void process(const float* x, int n, MidiOut& out);
    // Same, with the pitch estimates of this block (from a PitchTracker fed the same audio, e.g. the Engine's).
    // They are used for settings.ignoreSung instead of running the engine's own internal pitch tracker.
    // nullptr = run the internal tracker (only when ignoreSung is on).
    void process(const float* x, int n, MidiOut& out, const std::vector<PitchTracker::Estimate>* pitchEst);
    int sungSuppressed() const;        // onsets ignored by ignoreSung since prepare()/reset() (UI / tests)
    void allNotesOff(MidiOut& out, int sampleOffset);

    int latencySamples() const;        // onset → decision delay (follows settings.windowMs)
    int lastFired() const;             // slot index of most recent trigger, -1 none (for UI flash)
    float lastConfidence() const;

    // Persist trained slots (names, notes, velocity, window, examples) to/from a compact string.
    // Writes format version 2; reads versions 1 and 2.
    std::string serialize() const;
    bool deserialize(const std::string& s);

    // Offline helpers (also used by tests): feature vector for a mono hit that starts at x[0], computed with the
    // current settings.windowMs.
    std::vector<float> featuresFor(const float* x, int n) const;

private:
    struct Impl; Impl* impl = nullptr;
};

} // namespace vox
