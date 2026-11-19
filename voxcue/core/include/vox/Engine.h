#pragma once
#include <atomic>
#include "Midi.h"
#include "PitchTracker.h"
#include "NoteTracker.h"
#include "Triggers.h"
#include "Expression.h"

namespace vox {

// Top-level voice-to-MIDI engine. Pitch, triggers and expression can run at the same time.
class Engine {
public:
    void prepare(double sampleRate, int maxBlockSize);
    void reset();

    bool pitchOn = true;
    bool triggersOn = false;
    bool expressionOn = false;
    float inputGainDb = 0.0f;

    PitchTracker pitch;
    NoteTracker notes;
    TriggerEngine triggers;
    ExpressionEngine expression;
    KeyDetector keyDetect;
    bool autoKey = false;   // when true, NoteTracker root/scale follow keyDetect (major/minor)

    // mono input; MIDI events appended sorted by sampleOffset
    void process(const float* mono, int n, MidiOut& out);
    void allNotesOff(MidiOut& out, int sampleOffset = 0);
    int latencySamples() const;

    // Read-only UI state
    std::atomic<float> uiPitch{0}, uiLevelDb{-120};
    std::atomic<int> uiNote{-1};

private:
    std::vector<float> buf;
    std::vector<PitchTracker::Estimate> est;
    double sr = 48000.0;
};

} // namespace vox
