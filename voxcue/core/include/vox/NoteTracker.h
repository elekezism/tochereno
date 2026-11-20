#pragma once
#include <atomic>
#include <cstdint>
#include "Midi.h"
#include "PitchTracker.h"
#include "Scales.h"
#include "Chords.h"

namespace vox {

enum class BendMode { Off, Exact, Assisted };   // Exact ~ "follows the voice", Assisted ~ smoothed & pulled to notes

// Which notes the pitch bend applies to (F24). Only matters when chords play on their own channel:
// Melody bends the melody channel, Chords the chord channel, Both both. With chords off, or chords
// sharing the melody channel, the bend always goes to the melody channel. "Neither" = BendMode::Off.
enum class BendTarget { Melody, Chords, Both };

struct NoteSettings {
    int channel = 1;
    int root = 0;                     // pitch class of key, 0 = C
    Scale scale = Scale::Chromatic;
    // Allowed pitch classes for Scale::Custom (bit k = pitch class k, 0 = C; absolute, not
    // root-relative). 0 = chromatic. Default: C major.
    uint16_t customMask = 0x0AB5;
    bool keyLock = true;              // snap notes to scale
    int octaveShift = 0;              // -3..+3
    BendMode bend = BendMode::Off;
    BendTarget bendTarget = BendTarget::Melody;
    int bendRangeSemis = 2;           // must match synth's bend range
    float minConfidence = 0.55f;
    float gateDb = -50.0f;            // below this level: note off
    // Note stability. A note that starts from silence needs onsetMs of consistent pitch (fast
    // attack: ~3 analysis hops); a change from one held note to another needs minNoteMs.
    float onsetMs = 7.0f;
    float minNoteMs = 35.0f;
    float hysteresisCents = 40.0f;    // extra distance needed to move to a neighbouring note
    // Stickiness (F13) convenience, 0..1. When >= 0 it overrides hysteresisCents and minNoteMs with
    // a piecewise-linear map through these points:
    //   stickiness        0      0.5     1
    //   hysteresisCents   10     40      90
    //   minNoteMs         15     35      80
    // so 0.5 reproduces the defaults above. < 0 (default) = use hysteresisCents/minNoteMs as set.
    // It also sets the anchor strength of BendMode::Assisted (IntelliBend-style, F22): the soft-knee dead zone
    //   stickiness        0      0.5     1
    //   dead zone (semis) 0.10   0.30    0.55
    // (bend ~ dev^3 / (dev^2 + dz^2): within dz the bend is pulled towards 0). < 0 = the fixed 0.30.
    float stickiness = -1.0f;
    // Note timing in real singing (round 4; see NoteTracker.cpp). glideDetect: commit a legato change as soon as
    // a continuous glide has (nearly) arrived at the new note centre instead of waiting minNoteMs.
    // scoopBiasCents (0..45): notes from silence are snapped from pitch + this, so a scooped onset (singers start
    // flat) does not first send the scale neighbour below. 0 = plain nearest-note snapping.
    bool glideDetect = true;
    float scoopBiasCents = 25.0f;
    bool dynamicVelocity = true;      // velocity from level, else fixedVelocity
    int fixedVelocity = 100;
    bool chordsOn = false;
    ChordSettings chords;
};

// Stickiness used for instruments when NoteSettings::stickiness < 0 (see NoteTracker::instrumentMode).
constexpr float kInstrumentStickiness = 0.25f;

// Effective hysteresis / min note length for a stickiness value (see NoteSettings::stickiness).
float stickinessToHysteresisCents(float stickiness);
float stickinessToMinNoteMs(float stickiness);
float stickinessToAssistDeadZone(float stickiness);   // semitones (BendMode::Assisted)

// Converts pitch estimates into MIDI notes, bends and (optionally) chords.
class NoteTracker {
public:
    void prepare(double sampleRate);
    void reset();
    NoteSettings settings;
    // Runtime override (not a setting): snap chromatically regardless of scale/keyLock. Used by the
    // Engine while it listens for a key or collects sung notes.
    bool forceChromatic = false;
    // Runtime override set by the Engine for VoiceRange::Instrument: no scoop bias (instruments do not scoop), and
    // when settings.stickiness < 0 the stickiness map is used at kInstrumentStickiness instead of
    // hysteresisCents / minNoteMs (25 cents hysteresis, 25 ms minimum note).
    bool instrumentMode = false;
    void process(const std::vector<PitchTracker::Estimate>& est, MidiOut& out);
    void allNotesOff(MidiOut& out, int sampleOffset);
    int currentNote() const { return current; }     // -1 if none (melody note, octave-shifted, before chord expansion)
    float currentPitch() const { return pitch; }     // fractional MIDI pitch, 0 if unvoiced
    // False when settings.scale is Custom and the mask matches no built-in scale (F29).
    bool chordsAvailable() const;
    // Pitch classes notes are snapped to (for UI dots); kChromaticMask when not key-locked.
    uint16_t activeMask() const;
private:
    double sr = 48000.0;
    int current = -1;
    float pitch = 0.0f;
    struct State; State* st = nullptr;
public:
    NoteTracker(); ~NoteTracker();
    NoteTracker(const NoteTracker&) = delete; NoteTracker& operator=(const NoteTracker&) = delete;
};

// Ranked key candidate (root pitch class + 7-note built-in scale).
struct KeyCandidate {
    int root = 0;
    Scale scale = Scale::Major;
    float score = 0.0f;   // Pearson correlation with the scale template, -1..1
};

// Running key estimate from sung notes (F20). Ranks every 7-note built-in scale on every root by
// correlating the duration-weighted pitch-class histogram with a template per scale (1 for scale
// notes, 0 otherwise, extra weight on tonic, fifth and third) plus a small prior favouring
// Major / Natural Minor on ties between modes of the same note set.
class KeyDetector {
public:
    void reset();
    void addNote(int midiNote, float durationSec);
    // Best key so far: root pitch class 0..11, minor flag (minor third above the root), confidence 0..1.
    void best(int& root, bool& minor, float& confidence) const;
    void bestScale(int& root, Scale& scale, float& confidence) const;
    // Writes up to maxOut candidates, best first. Returns the count written. Allocation-free.
    int rank(KeyCandidate* out, int maxOut) const;
    // Pitch classes heard for at least minSec (60 ms by default).
    int distinctNotes(float minSec = 0.06f) const;
    static bool isCandidate(Scale s);   // 7-note built-in scales
private:
    double hist[12] = {};
};

// "Sing in notes" collector (F19): accumulates how long each pitch class sounded while active.
// start()/stop()/reset may be called from the UI thread while the audio thread calls addNote():
// all state is atomic.
class NoteCollector {
public:
    static constexpr float kMinSec = 0.08f;   // a pitch class needs >= 80 ms in total to count
    void start();                             // clears and activates
    void stop() { active.store(false); }
    std::atomic<bool> active{false};
    bool isActive() const { return active.load(); }
    void addNote(int midiNote, float sec);
    void clear();
    uint16_t mask() const;                    // pitch classes with >= kMinSec in total
    float seconds(int pitchClass) const;
    // Suggested key for the collected notes: the closest built-in scale (fewest differing notes,
    // 7-note scales preferred) whose root got the most singing time.
    int suggestedRoot() const;
    Scale suggestedScale() const;
    void suggestion(int& root, Scale& scale, int& distance) const;
private:
    std::atomic<float> hist[12] = {};
};

} // namespace vox
