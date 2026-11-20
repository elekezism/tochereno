#pragma once

// Pure plugin-side logic, factored out of the processor/editor so it can be unit tested headless
// (plugin/tests/PluginLogicTests.cpp). Depends on juce_core, the capture module and the vox core only.

#include <cstdint>
#include <juce_core/juce_core.h>

#include "MidiCapture.h"
#include "vox/Calibration.h"
#include "vox/Chords.h"
#include "vox/PitchTracker.h"
#include "vox/Scales.h"

namespace voxcue::logic {

//==============================================================================
// Capture filter (F11, F33). mode: 0 All, 1 Pitch, 2 Chords, 3 Triggers. chordChannelParam 0 means
// "same as the note channel". With chords on their own channel, Pitch records only the melody
// channel and Chords only the chord channel; on a shared channel both record that channel.
// Chords mode records nothing while chords are switched off.
void applyCaptureMode(capture::Settings& s, int mode, int noteChannel, int chordChannelParam, int triggerChannel,
                      bool chordsOn);
int effectiveChordChannel(int noteChannel, int chordChannelParam);

//==============================================================================
// Keys / custom scales (F16-F20)
inline bool isCustom(int scaleIndex) { return scaleIndex == int(vox::Scale::Custom); }
// Pitch-class mask the notes snap to for the given parameter values.
uint16_t activeMask(int scaleIndex, int root, int customMaskParam);
// Clicking a key toggles its pitch class in the custom scale. A built-in scale is first copied into the
// custom mask. Never returns an empty mask (removing the last note is refused).
uint16_t toggledCustomMask(int scaleIndex, int root, int customMaskParam, int pitchClass);
bool maskIsMinor(uint16_t mask, int root);              // minor third above root, no major third
juce::String maskNoteNames(uint16_t mask);              // "C D E G A"
juce::String keyName(int root, int scaleIndex);          // "A Natural Minor"
// Built-in scale used for chords: the scale itself, or the built-in scale a custom mask matches exactly.
bool chordScale(int scaleIndex, int root, int customMaskParam, vox::Scale& scale, int& chordRoot);

//==============================================================================
// Chords (F27/F28)
// Name of a chord from its notes (lowest = chord root assumed): suffix such as "", "m", "7", "maj7", "dim".
juce::String chordSuffix(const int* intervals, int n);
// Degree label such as "ii7 - Dm7" (en dash) for degree 0..6 of the key, or "II - Auto" for scales that are
// not 7-note scales.
juce::String chordDegreeLabel(int degree, int root, vox::Scale scale, vox::ChordQuality quality);
// Degree qualities (as parameter indices) of a preset for a scale.
void presetDegreeValues(int preset, vox::Scale scale, int out[7]);

// Keeps the chord preset and the 7 degree parameters consistent (run on the message thread):
//  - a newly chosen preset (or a key change while a preset is active) writes the preset's degrees;
//  - a degree edited by hand turns the preset into Custom;
//  - the first observation after reset() never overwrites degrees: a state whose degrees don't match
//    its preset is switched to Custom instead.
class ChordPresetSync {
public:
    struct Action {
        bool writeDegrees = false;
        int degrees[7] = {};
        bool setCustom = false;
    };
    Action update(int preset, vox::Scale scale, const int degrees[7]);
    void reset() { known = false; }
private:
    bool known = false;
    int lastPreset = -1;
    vox::Scale lastScale = vox::Scale::Chromatic;
    int lastDeg[7] = {};
};

//==============================================================================
// Calibration (F45): suggested values clamped to the parameter ranges.
struct CalibrationParams {
    float inputGainDb = 0.0f;
    float noteGateDb = -50.0f;
    float trigGateDb = -45.0f;
    float exprFloorDb = -60.0f;
    float exprCeilDb = -6.0f;
    // Round 5: trigger sensitivity from the measured dynamic range. Only applied when the voice step found
    // enough separate events (CalibrationResult::eventCount >= kMinCalibrationEvents); otherwise the user's
    // current sensitivity is kept.
    bool setTrigSensitivity = false;
    float trigSensitivity = 0.5f;
};
inline constexpr int kMinCalibrationEvents = 4;
CalibrationParams calibrationParams(const vox::CalibrationResult& r);

//==============================================================================
// State migration: updates an APVTS state saved by an older VoxCue (<VoxCue><PARAM id= value=/>...) in place.
//  - vowelOn (round 1-2: one switch for A/E/O) -> aOn/eOn/oOn, when those are missing;
//  - no stickiness parameter but hand-tuned hysteresis/minNoteMs -> pitchAdvanced on (keeps the old feel);
//  - no chordPreset parameter but degrees that are not all Auto -> chordPreset = Custom;
//  - no autoKey parameter -> autoKey = off (round 5 made Auto key the default for NEW instances only, so an old
//    project keeps its manual key).
// Returns the number of PARAM entries added.
int migrateLegacyState(juce::XmlElement& state);
// Value of a PARAM entry, or `fallback` when it is missing.
float stateParam(const juce::XmlElement& state, const juce::String& id, float fallback);

//==============================================================================
// Voice range (F51 / F47). range = int(vox::VoiceRange), clamped.
vox::VoiceRange voiceRangeFromParam(int range);
// Pitch analysis window of a range in ms at a sample rate (what the Play tab shows).
double voiceRangeLatencyMs(int range, double sampleRate);
// "Tenor (98-520 Hz)" style label for menus / tooltips.
juce::String voiceRangeDescription(int range);
// Stickiness to set after the voice range changed from oldRange to newRange, or a negative value for "leave it".
// Stickiness is only changed while it still sits at the old range's default (vox::Engine::defaultStickiness), i.e.
// the user has not touched it: picking Instrument then sets the instrument default, and leaving Instrument
// restores the voice default.
float stickinessForRangeChange(int oldRange, int newRange, float currentStickiness);

} // namespace voxcue::logic
