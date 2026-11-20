#pragma once

// MIDI Capture with Clip History (spec F07-F11), built into the plugin.
//
// Audio thread: every MIDI message VoxCue emits is pushed into an EventFifo together with an
// absolute sample position and the host transport (bpm / ppq / playing).
// Message thread: MidiCapture drains the FIFO, splits the stream into takes (silence gaps or host
// start/stop), cleans each take, suggests a key, and exports takes as standard MIDI files.
//
// Everything here only depends on juce_core / juce_audio_basics so it can be unit tested headless
// (see plugin/tests/CaptureTests.cpp).

#include <atomic>
#include <cstdint>
#include <deque>
#include <vector>
#include <juce_audio_basics/juce_audio_basics.h>

namespace voxcue::capture {

//==============================================================================
// Audio -> message thread transport
struct Event {
    enum Flags : uint8_t {
        hostPlaying = 1,     // host transport was running
        hasPpq = 2,          // ppq is valid
        transport = 4,       // transport change marker (no MIDI payload); hostPlaying = new state
    };
    juce::int64 samplePos = 0;   // absolute sample position (plugin's own running clock)
    double bpm = 0.0;            // host tempo, 0 = unknown
    double ppq = 0.0;            // host ppq position at this event
    uint8_t status = 0, data1 = 0, data2 = 0;
    uint8_t flags = 0;
};

// Single-producer / single-consumer lock-free queue (juce::AbstractFifo). No allocation after construction.
class EventFifo {
public:
    explicit EventFifo(int capacity = 8192);
    bool push(const Event& e);                 // audio thread; false (and counted) when full
    int pop(Event* dest, int maxEvents);       // message thread
    int dropped() const { return droppedCount.load(std::memory_order_relaxed); }
    void reset();                              // only when neither side is running
private:
    juce::AbstractFifo fifo;
    std::vector<Event> buffer;
    std::atomic<int> droppedCount{0};
};

//==============================================================================
// Take data
struct Note {
    double start = 0.0, end = 0.0;   // seconds from take start
    int note = 60, velocity = 100, channel = 1;
    double length() const { return end - start; }
};

struct Control {        // CC or pitch bend
    double time = 0.0;  // seconds from take start
    uint8_t status = 0, data1 = 0, data2 = 0;
};

struct KeyGuess {
    int root = -1;          // 0..11, -1 = no notes
    bool minor = false;
    float score = 0.0f;     // Pearson correlation with the Krumhansl-Kessler profile (-1..1)
    bool valid() const { return root >= 0; }
    juce::String name() const;        // "A minor"
    juce::String shortName() const;   // "A min"
};

struct CleanOptions {
    double minNoteMs = 40.0;          // melodic notes shorter than this are removed (ghost notes)
    double mergeGapMs = 20.0;         // same-pitch notes separated by less than this are joined
    double transitionalMaxMs = 90.0;  // max length of a "passing" note between two longer notes
    uint16_t percussionChannels = 0;  // bit (ch-1): channels treated as drum triggers
};

struct Take {
    int id = 0;
    juce::Time started;               // wall clock, for the list
    double sampleRate = 48000.0;
    double bpm = 120.0;               // host tempo at take start (120 if unknown)
    bool bpmFromHost = false;
    bool hasPpq = false;
    double startPpq = 0.0;            // host ppq at take start (when hasPpq)
    double lengthSec = 0.0;
    uint16_t percussionChannels = 0;
    int keyRootAtCapture = 0;         // the key VoxCue was set to while recording (F10 "original key")
    bool keyMinorAtCapture = false;
    std::vector<Note> raw, cleaned;
    std::vector<Control> controls;
    KeyGuess key;                     // suggested key (from the cleaned notes)

    // View / export options (per take, changed from the UI)
    bool useCleaned = true;
    bool quantise = false;
    int transpose = 0;                // semitones applied to melodic notes (0 = original key)

    const std::vector<Note>& source() const { return useCleaned ? cleaned : raw; }
    int noteCount() const { return int(source().size()); }
};

struct Settings {
    bool armed = true;
    bool capturePitch = true, captureChords = true, captureTriggers = true;
    int pitchChannel = 1, chordChannel = 1, triggerChannel = 10;
    double takeGapSec = 2.0;
    // Latency compensation: MIDI from VoxCue's engine lags the voice by its analysis window. Events on the
    // trigger channel are moved earlier by triggerLatencySamples, all others by pitchLatencySamples, so
    // takes sit on the host's bar grid where they were performed (0 = off).
    int pitchLatencySamples = 0, triggerLatencySamples = 0;
    int userRoot = 0;                 // currently selected key (for "transpose to key")
    bool userMinor = false;
    CleanOptions clean;
};

//==============================================================================
// Pure helpers (unit tested)
std::vector<Note> cleanNotes(std::vector<Note> notes, const CleanOptions& opt);
std::vector<Note> quantiseNotes(std::vector<Note> notes, double bpm, int stepsPerBeat = 4);
KeyGuess suggestKey(const std::vector<Note>& notes, uint16_t excludeChannels = 0);
// Semitones (-6..+5) that move `from` root onto `toRoot` (mode mismatch: root shift only).
int transposeToRoot(const KeyGuess& from, int toRoot);
juce::String keyName(int root, bool minor, bool shortForm = false);

struct RenderedTake {
    std::vector<Note> notes;
    std::vector<Control> controls;
    double bpm = 120.0;
    double lengthSec = 0.0;           // including lead-in
    double leadInSec = 0.0;           // silence before the take so the clip starts on a bar line
};
// Applies the take's options (raw/clean, transpose, bar alignment, quantise) in that order.
RenderedTake renderTake(const Take& take);

// Type-1 standard MIDI file at `ppq` ticks per quarter: track 0 = tempo/time signature,
// then one track per MIDI channel.
juce::MidiFile makeMidiFile(const Take& take, int ppq = 960);
bool writeMidiFile(const Take& take, const juce::File& file, int ppq = 960);
juce::String suggestedFileName(const Take& take);   // "VoxCue Take 3 - A min 120bpm.mid"

//==============================================================================
// Take recorder (message thread only).
class MidiCapture {
public:
    static constexpr int kMaxTakes = 20;

    void setSettings(const Settings& s);
    const Settings& getSettings() const { return settings; }
    void setSampleRate(double sr);

    void handle(const Event& e);
    // Call regularly with the audio clock: closes the open take after `takeGapSec` of silence.
    void update(juce::int64 nowSample);

    bool isRecording() const { return open; }
    double liveLengthSec(juce::int64 nowSample) const;
    int liveNoteCount() const { return open ? int(current.raw.size()) : 0; }

    // Newest take first.
    const std::deque<Take>& takes() const { return history; }
    Take* findTake(int id);
    bool removeTake(int id);
    void clear();
    // Bumped on every change to the take list or a take (UI polls this).
    int changeCount() const { return changes; }
    void touch() { ++changes; }

    // Writes the take to <temp>/VoxCue/<name>.mid (used for drag-and-drop). Returns {} on failure.
    static juce::File exportToTemp(const Take& take);

private:
    void startTake(juce::int64 at, const Event& e);
    void finishTake(juce::int64 at);
    void closeHeld(int channel, juce::int64 at);   // channel 0 = all
    void closeHeldNote(int channel, int note, juce::int64 at);
    bool wants(int channel) const;
    double secs(juce::int64 at) const { return double(at - takeStart) / sampleRate; }

    Settings settings;
    double sampleRate = 48000.0;
    std::deque<Take> history;
    Take current;
    bool open = false;
    bool startedByHost = false;   // take opened by host Play: stays open until the first note
    juce::int64 takeStart = 0, lastActivity = 0;
    struct Held { int channel, note; size_t index; };
    std::vector<Held> held;
    int nextId = 1;
    int changes = 0;
};

} // namespace voxcue::capture
