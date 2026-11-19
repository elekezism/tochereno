#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "Midi.h"

namespace vox {

// Few-shot percussive "mouth sound" triggers: onset detection + short-window features + nearest-neighbour classifier.
constexpr int kMaxTriggerSlots = 8;

struct TriggerSlot {
    std::string name = "Slot";
    int note = 36;                 // MIDI note sent when recognised
    bool enabled = true;
    std::vector<std::vector<float>> examples;  // training feature vectors
};

struct TriggerSettings {
    int channel = 10;
    float sensitivity = 0.5f;      // 0..1 onset sensitivity
    float gateDb = -45.0f;         // ignore onsets quieter than this
    float minIntervalMs = 60.0f;   // retrigger guard
    float noteLengthMs = 80.0f;    // note-off after this time
    bool dynamicVelocity = true;
    int fixedVelocity = 110;
    float minMatch = 0.0f;         // 0..1; below this similarity → no trigger (0 = always fire best slot)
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
    void armTraining(int slot);        // -1 disarms
    int  trainingSlot() const;
    int  examplesIn(int slot) const;
    void clearSlot(int slot);

    void process(const float* x, int n, MidiOut& out);
    void allNotesOff(MidiOut& out, int sampleOffset);

    int latencySamples() const;        // onset → decision delay (feature window)
    int lastFired() const;             // slot index of most recent trigger, -1 none (for UI flash)
    float lastConfidence() const;

    // Persist trained slots (names, notes, examples) to/from a compact string.
    std::string serialize() const;
    bool deserialize(const std::string& s);

    // Offline helpers (also used by tests): feature vector for a mono hit that starts at x[0].
    std::vector<float> featuresFor(const float* x, int n) const;

private:
    struct Impl; Impl* impl = nullptr;
};

} // namespace vox
