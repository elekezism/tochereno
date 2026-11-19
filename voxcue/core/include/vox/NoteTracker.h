#pragma once
#include "Midi.h"
#include "PitchTracker.h"
#include "Scales.h"
#include "Chords.h"

namespace vox {

enum class BendMode { Off, Exact, Assisted };   // Exact ~ "follows the voice", Assisted ~ smoothed & pulled to notes

struct NoteSettings {
    int channel = 1;
    int root = 0;                     // pitch class of key, 0 = C
    Scale scale = Scale::Chromatic;
    bool keyLock = true;              // snap notes to scale
    int octaveShift = 0;              // -3..+3
    BendMode bend = BendMode::Off;
    int bendRangeSemis = 2;           // must match synth's bend range
    float minConfidence = 0.55f;
    float gateDb = -50.0f;            // below this level: note off
    float minNoteMs = 35.0f;          // a pitch must be stable this long before a note starts / changes
    float hysteresisCents = 40.0f;    // extra distance needed to move to a neighbouring note
    bool dynamicVelocity = true;      // velocity from level, else fixedVelocity
    int fixedVelocity = 100;
    bool chordsOn = false;
    ChordSettings chords;
};

// Converts pitch estimates into MIDI notes, bends and (optionally) chords.
class NoteTracker {
public:
    void prepare(double sampleRate);
    void reset();
    NoteSettings settings;
    void process(const std::vector<PitchTracker::Estimate>& est, MidiOut& out);
    void allNotesOff(MidiOut& out, int sampleOffset);
    int currentNote() const { return current; }     // -1 if none (root note before chord expansion)
    float currentPitch() const { return pitch; }     // fractional MIDI pitch, 0 if unvoiced
private:
    double sr = 48000.0;
    int current = -1;
    float pitch = 0.0f;
    struct State; State* st = nullptr;
public:
    NoteTracker(); ~NoteTracker();
    NoteTracker(const NoteTracker&) = delete; NoteTracker& operator=(const NoteTracker&) = delete;
};

// Running key estimate from sung notes (Krumhansl-Schmuckler profiles, major/minor).
class KeyDetector {
public:
    void reset();
    void addNote(int midiNote, float durationSec);
    // Best key so far: root pitch class 0..11, minor flag, correlation 0..1.
    void best(int& root, bool& minor, float& confidence) const;
private:
    double hist[12] = {};
};

} // namespace vox
