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
    // Pitch range preset (F51 / F47). Applied in prepare() and at the start of the next process() call after a
    // change (no allocation, so it may change between blocks). Higher ranges shorten the pitch analysis window:
    // latencySamples() follows at once, so re-report the latency to the host after changing it. Instrument also
    // switches the note tracker to instrument defaults (NoteTracker::instrumentMode).
    VoiceRange voiceRange = VoiceRange::Full;
    // Suggested NoteSettings::stickiness for a range: 0.5 for voices, kInstrumentStickiness for Instrument
    // (Vochlea advises mid-to-low stickiness for instruments).
    static float defaultStickiness(VoiceRange r);

    PitchTracker pitch;
    NoteTracker notes;
    TriggerEngine triggers;
    ExpressionEngine expression;
    KeyDetector keyDetect;
    NoteCollector collector;

    // Auto key detect (F20). While listening, notes are snapped chromatically and fed (with their
    // real sounding time) to keyDetect. Once at least autoKeyMinNotes distinct pitch classes were
    // heard and the best candidate's confidence >= autoKeyThreshold, the key locks: notes.settings
    // root/scale are set to it and stay until redetectKey() (or autoKey is switched off and on).
    bool autoKey = false;
    float autoKeyThreshold = 0.6f;
    int autoKeyMinNotes = 6;
    void redetectKey();                 // thread-safe: forget the detected key and listen again
    bool keyLocked() const { return uiKeyLocked.load(); }

    // Sing-in-notes (F19): call collector.start() / collector.stop() (any thread). While active,
    // notes are snapped chromatically and their sounding time is collected.
    // applyCollectedNotes(): settings.scale = Custom, customMask = collector.mask(), root =
    // collector.suggestedRoot(); stops the collector. Returns false (and changes nothing) if no
    // note was collected. Call between process() calls (it writes notes.settings).
    bool applyCollectedNotes();

    // mono input; MIDI events appended sorted by sampleOffset
    void process(const float* mono, int n, MidiOut& out);
    void allNotesOff(MidiOut& out, int sampleOffset = 0);
    int latencySamples() const;

    // Read-only UI state
    std::atomic<float> uiPitch{0}, uiLevelDb{-120};
    std::atomic<int> uiNote{-1};
    // Auto key UI state: best candidate so far (or the locked key), its confidence, lock flag and
    // the number of distinct pitch classes heard. uiKeyScale holds int(Scale).
    std::atomic<int> uiKeyRoot{0}, uiKeyScale{int(Scale::Major)}, uiKeyNotes{0};
    std::atomic<float> uiKeyConfidence{0.0f};
    std::atomic<bool> uiKeyLocked{false};
    std::atomic<int> uiCollectedMask{0};   // collector.mask() while collecting

private:
    std::vector<float> buf;
    std::vector<PitchTracker::Estimate> est;
    double sr = 48000.0;
    bool keyIsLocked = false;
    bool prevAutoKey = false;
    VoiceRange appliedRange = VoiceRange::Full;
    void applyVoiceRange();
    std::atomic<bool> redetectRequest{false};
};

} // namespace vox
