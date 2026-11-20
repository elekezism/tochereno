#pragma once
#include "Midi.h"

namespace vox {

// One control dial (F42/F43): on/off, CC number and output range. The dial's 0..1 value is mapped linearly to
// outMin..outMax (0..127 each); outMin > outMax inverts the dial.
struct DialSettings {
    bool on = true;
    int cc = 0;
    int outMin = 0;
    int outMax = 127;
};

enum ExpressionDial { kDialEnv = 0, kDialA = 1, kDialE = 2, kDialO = 3, kNumDials = 4 };

struct ExpressionSettings {
    int channel = 1;
    DialSettings env{true, 11};   // voice level → CC (expression)
    DialSettings a{true, 20}, e{true, 21}, o{true, 22};   // vowel likeness → 3 CCs
    float envAttackMs = 5.0f, envReleaseMs = 120.0f;
    float floorDb = -60.0f, ceilDb = -6.0f;   // level mapping range
    float smoothingMs = 30.0f;                // CC smoothing
    float maxRateHz = 200.0f;                 // CC message rate limit
};

struct VowelState {
    float a = 0, e = 0, o = 0;     // 0..1 likeness (sum ≤ 1)
    float f1 = 0, f2 = 0;          // estimated formants in Hz (0 if unvoiced)
    float level = 0;               // 0..1 envelope
    bool voiced = false;
};

// Level envelope + LPC formant-based vowel detector, emitting MIDI CC.
class ExpressionEngine {
public:
    ExpressionEngine(); ~ExpressionEngine();
    ExpressionEngine(const ExpressionEngine&) = delete; ExpressionEngine& operator=(const ExpressionEngine&) = delete;
    void prepare(double sampleRate, int maxBlockSize);
    void reset();
    ExpressionSettings settings;
    void process(const float* x, int n, MidiOut& out);
    VowelState state() const;

    // MAP / MIDI-learn helper (F44). Thread-safe (atomic); dial = kDialEnv/A/E/O (0..3), others ignored.
    // From the next processed block, for kLearnSeconds only that dial's CC is sent, sweeping 0 → 127 → 0 (whether or
    // not the dial is on), and all other dials are muted, so a DAW in MIDI-learn mode latches the right controller.
    // Afterwards normal output resumes and every enabled dial re-sends its current value. A new request restarts it.
    static constexpr float kLearnSeconds = 1.0f;
    void requestLearn(int dial);
    int learningDial() const;   // dial currently sweeping, -1 if none (for UI)
private:
    struct Impl; Impl* impl = nullptr;
};

} // namespace vox
