#pragma once
#include "Midi.h"

namespace vox {

struct ExpressionSettings {
    int channel = 1;
    bool envOn = true;   int envCC = 11;   // voice level → CC (expression)
    bool vowelOn = true; int ccA = 20, ccE = 21, ccO = 22;   // vowel likeness → 3 CCs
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
private:
    struct Impl; Impl* impl = nullptr;
};

} // namespace vox
