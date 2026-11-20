#pragma once

// Parameter IDs shared by the processor, the editor and the headless plugin-logic tests.
// FL Studio (and every other host) saves parameter values by these IDs: never rename one, only add.

#include <juce_core/juce_core.h>

namespace voxcue::pid {
// Engine
inline constexpr const char* pitchOn = "pitchOn";
inline constexpr const char* triggersOn = "triggersOn";
inline constexpr const char* expressionOn = "expressionOn";
inline constexpr const char* inputGain = "inputGain";
inline constexpr const char* autoKey = "autoKey";
inline constexpr const char* autoKeyThreshold = "autoKeyThresh";   // round 3
inline constexpr const char* monitor = "monitor";             // Silent / Monitor input / Preview synth
inline constexpr const char* previewLevel = "previewLevel";
inline constexpr const char* reportLatency = "reportLatency";
// Capture
inline constexpr const char* captureArm = "captureArm";
inline constexpr const char* captureMode = "captureMode";     // All / Pitch / Chords / Triggers
inline constexpr const char* takeGap = "takeGap";
inline constexpr const char* capMinNote = "capMinNote";
inline constexpr const char* capLatencyComp = "capLatComp";   // round 3: shift takes by the analysis delay
// Notes
inline constexpr const char* noteChannel = "noteChannel";
inline constexpr const char* root = "root";
inline constexpr const char* scale = "scale";
inline constexpr const char* customMask = "customMask";       // round 3: 12-bit pitch-class set (bit 0 = C)
inline constexpr const char* keyLock = "keyLock";
inline constexpr const char* octave = "octave";
inline constexpr const char* bendMode = "bendMode";
inline constexpr const char* bendTarget = "bendTarget";       // round 3: Melody / Chords / Both
inline constexpr const char* bendRange = "bendRange";
inline constexpr const char* minConfidence = "minConfidence";
inline constexpr const char* noteGate = "noteGate";
inline constexpr const char* minNoteMs = "minNoteMs";
inline constexpr const char* hysteresis = "hysteresis";
inline constexpr const char* stickiness = "stickiness";       // round 3: 0..1, drives hysteresis + min note
inline constexpr const char* pitchAdvanced = "pitchAdvanced"; // round 3: use hysteresis/minNoteMs directly
inline constexpr const char* onsetMs = "onsetMs";             // round 3
inline constexpr const char* voiceRange = "voiceRange";       // round 5: vox::VoiceRange (Full .. Instrument)
inline constexpr const char* glideDetect = "glideDetect";     // round 5: NoteSettings::glideDetect
inline constexpr const char* scoopBias = "scoopBias";         // round 5: NoteSettings::scoopBiasCents (0..45)
inline constexpr const char* noteDynVel = "noteDynVel";
inline constexpr const char* noteFixedVel = "noteFixedVel";
inline constexpr const char* chordsOn = "chordsOn";
inline constexpr const char* voicing = "voicing";
inline constexpr const char* inversion = "inversion";
inline constexpr const char* rootBass = "rootBass";
inline constexpr const char* chordPreset = "chordPreset";     // round 3
inline constexpr const char* chordFollow = "chordFollow";     // round 3
inline constexpr const char* chordOctave = "chordOctave";     // round 3
inline constexpr const char* chordChannel = "chordChannel";   // round 3: 0 = same as the note channel
inline constexpr const char* chordMelody = "chordMelody";     // round 3: also play the sung note
inline juce::String degree(int i) { return "chordDeg" + juce::String(i + 1); }
// Triggers
inline constexpr const char* trigChannel = "trigChannel";
inline constexpr const char* trigSensitivity = "trigSensitivity";
inline constexpr const char* trigGate = "trigGate";
inline constexpr const char* trigMinInterval = "trigMinInterval";
inline constexpr const char* trigNoteLength = "trigNoteLength";
inline constexpr const char* trigDynVel = "trigDynVel";
inline constexpr const char* trigFixedVel = "trigFixedVel";
inline constexpr const char* trigMinMatch = "trigMinMatch";
inline constexpr const char* trigWindow = "trigWindow";       // round 3: analysis window (ms)
inline constexpr const char* trigPerPass = "trigPerPass";     // round 3: examples per training pass
inline constexpr const char* ignoreSung = "ignoreSung";       // round 5: TriggerSettings::ignoreSung
inline juce::String slotNote(int i) { return "slot" + juce::String(i + 1) + "Note"; }
inline juce::String slotOn(int i) { return "slot" + juce::String(i + 1) + "On"; }
inline juce::String slotDynVel(int i) { return "slot" + juce::String(i + 1) + "DynVel"; }   // round 3
inline juce::String slotVel(int i) { return "slot" + juce::String(i + 1) + "Vel"; }         // round 3
// Expression. ENV keeps its round-1 IDs (envOn / envCC); the vowel CC numbers keep ccA/ccE/ccO.
// vowelOn (one switch for all three vowels) is kept for old projects only: it is migrated to
// aOn/eOn/oOn when a state without those is loaded and is not used otherwise.
inline constexpr const char* exprChannel = "exprChannel";
inline constexpr const char* envOn = "envOn";
inline constexpr const char* envCC = "envCC";
inline constexpr const char* envMin = "envMin";   // round 3
inline constexpr const char* envMax = "envMax";
inline constexpr const char* vowelOn = "vowelOn"; // legacy
inline constexpr const char* aOn = "aOn";         // round 3
inline constexpr const char* eOn = "eOn";
inline constexpr const char* oOn = "oOn";
inline constexpr const char* ccA = "ccA";
inline constexpr const char* ccE = "ccE";
inline constexpr const char* ccO = "ccO";
inline constexpr const char* aMin = "aMin";       // round 3
inline constexpr const char* aMax = "aMax";
inline constexpr const char* eMin = "eMin";
inline constexpr const char* eMax = "eMax";
inline constexpr const char* oMin = "oMin";
inline constexpr const char* oMax = "oMax";
inline constexpr const char* envAttack = "envAttack";
inline constexpr const char* envRelease = "envRelease";
inline constexpr const char* exprFloor = "exprFloor";
inline constexpr const char* exprCeil = "exprCeil";
inline constexpr const char* exprSmoothing = "exprSmoothing";

// Per-dial IDs, indexed by vox::ExpressionDial (ENV, A, E, O).
inline const char* dialOn(int d) { static const char* const ids[4] = {envOn, aOn, eOn, oOn}; return ids[d & 3]; }
inline const char* dialCC(int d) { static const char* const ids[4] = {envCC, ccA, ccE, ccO}; return ids[d & 3]; }
inline const char* dialMin(int d) { static const char* const ids[4] = {envMin, aMin, eMin, oMin}; return ids[d & 3]; }
inline const char* dialMax(int d) { static const char* const ids[4] = {envMax, aMax, eMax, oMax}; return ids[d & 3]; }
} // namespace voxcue::pid
