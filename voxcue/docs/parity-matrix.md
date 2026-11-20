# VoxCue vs. Dubler 2: parity matrix

Compiled at round 3 (2026-11-20) against every row of [dubler2-feature-spec.md](dubler2-feature-spec.md).

**How it was judged.** Core status comes from `core/` and its tests. Plugin status comes from reading `plugin/Source/*` as it stands at the end of round 3. The plugin was not built or run for this review. The round-3 UI items (chord preset/channel/follow, custom-scale editing, sing in notes, auto-key UI, stickiness, bend target, per-slot velocity, training feedback, CC ranges with MAP learn, calibration wizard) are all present in `PluginEditor.h/.cpp` and wired to parameters in `ParamIDs.h` / `PluginProcessor.cpp`. They are therefore marked Done and tagged *(r3)*. None needed the "In progress (round 3)" status. Measured quality figures come from `tests/test_realism.cpp`.

Status values:

- **Done**: equivalent behaviour.
- **Better**: equivalent, and it removes a documented Dubler limitation.
- **Partial**: part of the behaviour is missing.
- **Missing**: not implemented.
- **N/A**: does not apply to an in-host plugin.

## Summary

| Status | Count | Rows |
|---|---|---|
| Done | 38 | F02 F03 F06 F08 F09 F11 F12 F14–F21 F23–F29 F31–F39 F41–F45 F48 F49 |
| Better | 9 | F01 F04 F05 F07 F10 F13 F30 F40 F52 |
| Partial | 3 | F22 F47 F51 |
| Missing | 1 | F50 |
| N/A | 2 | F46 F53 |

**Score: 47 of 53 rows are Done or Better (89 %).** Leaving out the two N/A rows, the score is 47 of 51 (92 %).

## Matrix

| ID | Feature | VoxCue status | Where it lives | Notes |
|---|---|---|---|---|
| F01 | Live mic → MIDI, any mic | Better | `vox::Engine` (core); `plugin/CMakeLists.txt` (VST3 + Standalone, AU on macOS) | Runs inside the DAW and also as a standalone. No separate app or process. Measured CPU is not documented. |
| F02 | Tabbed UI (Play/Train/Key/Chords/Assign/Learn) | Done | `VoxCueEditor` tabs: Play, Key, Train, Chords, Assign, Capture, Settings | Has no Learn tab (see F50). |
| F03 | Profiles: save, duplicate, home page | Done | `ProfileManager` (`Profiles.h/.cpp`), `ProfileBar`, `VoxCueProcessor::loadProfile/saveProfile`, factory profiles | Save, Save as, Duplicate, Rename and Delete. Full state, including trained triggers, is stored as `.voxprofile` XML. |
| F04 | Virtual MIDI port | Better | `producesMidi() = true`; MIDI goes straight to the host | No driver, no port and no launch order. This removes pain point 5. |
| F05 | FL Studio setup | Better | `docs/fl-studio-setup.md` | Load the plugin and route its MIDI out. No MIDI-settings dance, and no ASIO conflict with "FL Studio ASIO". |
| F06 | Separate channels: pitch 1, triggers 10, chords own | Done | `NoteSettings::channel`, `TriggerSettings::channel`, `ChordSettings::channel`, `ExpressionSettings::channel`; Assign tab | Defaults are 1 / 10 / same as melody / 1. |
| F07 | MIDI Capture companion plugin | Better | `capture::MidiCapture`, `CapturePanel` (Capture tab) | Built into the same plugin, so no second instance and no connection step. Takes split on gaps or on transport start/stop. Records host BPM. |
| F08 | Clip history, drag to track | Done | `CaptureView.cpp` (`performExternalDragDropOfFiles`), `suggestedFileName` | Takes are exported as SMF and dragged out. |
| F09 | Clean-up of ghost/transitional notes | Done | `capture::cleanNotes` (`CleanOptions::minNoteMs` = 40 ms), `capMinNote` | Removes short notes. It does not yet *merge* a transitional note into the following note (see gap 1). |
| F10 | Re-key a take with a suggested key | Better | `capture::suggestKey`, `Take::transpose`, `keyRootAtCapture` | Recording is not blocked while Auto Key is listening (pain point 8). |
| F11 | Capture modes pitch / chords / triggers | Done | `captureMode` param (All / Pitch / Chords / Triggers) | |
| F12 | Monophonic pitch → nearest allowed note, with pitch display | Done | `PitchTracker` (streaming YIN), `NoteTracker`; `NoteDisplay` + `KeyboardStrip` on Play | Shows a keyboard strip with the sung-pitch marker, not a wheel. |
| F13 | Stickiness | Better | `NoteSettings::stickiness` → hysteresis + min note (`stickinessToHysteresisCents/MinNoteMs`); `stickiness`, `pitchAdvanced`, `onsetMs`, `hysteresis`, `minNoteMs` params *(r3)* | A single knob by default. Advanced mode splits onset speed from hold (pain point 2). Realism test: stickiness 0 raises recall to 0.95 but gives 30 ghost notes in 40. |
| F14 | Input level / sensitivity | Done | `Engine::inputGainDb` (`inputGain`), `noteGate`, `minConfidence` | Calibration (F45) sets it. |
| F15 | Automatic octave + octave shift | Done | absolute pitch tracking; `NoteSettings::octaveShift` −3..+3 | |
| F16 | Always key-restricted, Chromatic = unrestricted | Done | `snapToScale`, `NoteSettings::keyLock` | There is also a key-lock off switch. |
| F17 | ~15 built-in scales | Done | `vox::Scale` (15 built-ins + Custom), `scaleName` | |
| F18 | Custom scales via keyboard/dots | Done | `NoteSettings::customMask`, `KeyboardStrip::onToggle`, `toggleCustomNote` *(r3)* | |
| F19 | Sing in notes + suggested key | Done | `NoteCollector`, `Engine::applyCollectedNotes`; Key tab "Sing in notes" / Apply / suggestion *(r3)* | |
| F20 | Auto key detect, re-run | Done | `KeyDetector`, `Engine::autoKey` / `redetectKey`; Key-tab status, threshold, Re-detect *(r3)* | Off by default for new profiles. Dubler makes it the default. |
| F21 | Pitch bend with range | Done | `NoteSettings::bend`, `bendRangeSemis` (1..24) | |
| F22 | IntelliBend (anchored near note centre) | Partial | `BendMode::Assisted` (soft-knee 0.3-semitone dead zone, 40 ms smoothing) | Anchor strength is fixed. Dubler ties it to Stickiness. |
| F23 | TruBend (literal bend) | Done | `BendMode::Exact` | |
| F24 | Bend target melody / chords / both / neither | Done | `NoteSettings::bendTarget` (`BendTarget`), `bendTarget` param *(r3)*; neither = bend Off | |
| F25 | 12-TET only | Done | same as Dubler | Exact bend gives continuous pitch. There are no tuning tables in either product. |
| F26 | Chord generator from key | Done | `chordFor`, `NoteSettings::chordsOn` | |
| F27 | Per-degree chord mapping dropdowns | Done | `ChordSettings::degree[7]`, `chordDegN` params, Chords tab | There is no separate "suggested chords" list. Presets cover that need. |
| F28 | Chord presets (Triads, Pop Basic, Pop Advanced) | Done | `ChordPreset` (Triads, Sevenths, PopBasic, PopAdvanced, Custom), `chordPreset` param *(r3)* | |
| F29 | Chords need a recognised scale | Done | `chordsAvailable`, `matchBuiltinScale`; Chords/Key-tab warning | |
| F30 | Voicings Block / Cluster / Spread | Better | `Voicing`, `ChordSettings::inversion` (0..3) | Adds an inversion control (pain point 7). |
| F31 | Follow / fixed-octave shift | Done | `ChordSettings::follow`, `octave`; `chordFollow` / `chordOctave` *(r3)* | |
| F32 | Root note bassline | Done | `ChordSettings::includeRootBass` | |
| F33 | Melody + chord on separate channels | Done | `ChordSettings::channel`, `playMelodyNote`; `chordChannel`, `chordMelody` *(r3)* | |
| F34 | User-trained triggers alongside pitch | Done | `TriggerEngine` (onset + MFCC + k-NN) | Realism test: 100 % on dry 4-sound beatbox and 95.8 % in a reverberant room. When triggers run during singing they also fire on sung syllables (see gap 5). |
| F35 | ~12 repetitions per pass | Done | `armTraining`, `examplesPerPass` (`trigPerPass`) *(r3)*, `examplesThisPass` progress | |
| F36 | Up to 8 slots | Done | `kMaxTriggerSlots = 8` | |
| F37 | Per-trigger note, first = 36 | Done | `TriggerSlot::note`, `slotNNote` | |
| F38 | Velocity follows force, per-trigger fixed | Done | `TriggerSlot::dynamicVelocity/fixedVelocity`, `slotNDynVel/Vel` *(r3)* | Realism: mean velocity 53 / 103 / 127 at −18 / 0 / +18 dB. |
| F39 | Trigger sensitivity | Done | `TriggerSettings::sensitivity` (onset ratio + velocity curve) | |
| F40 | Closest-match classifier | Better | k-NN with `minMatch`; `consistency`, `confusion`, `mostConfusedWith`, `lastConfidence`; pad meters *(r3)* | Shows confidence and confusion, which addresses pain point 3. |
| F41 | Triggers captured | Done | capture mode Triggers / All | |
| F42 | A / E / O + ENV dials → CC | Done | `ExpressionEngine` (LPC formants + envelope) | Realism: target vowel dominates in 16 of 16 cases (male/female, dry/room). /i/ folds into E and /u/ into O. |
| F43 | Per-dial CC, range, on/off | Done | `DialSettings` (`envOn/aOn/…`, `envCC/ccA/…`, `*Min/*Max`) *(r3)* | Defaults: CC 11 / 20 / 21 / 22. |
| F44 | MAP / MIDI-learn helper | Done | `ExpressionEngine::requestLearn` (1 s sweep, others muted); MAP buttons *(r3)* | |
| F45 | Mic calibration, re-run from input meter | Done | `vox::Calibrator` (noise 2 s + voice 4 s), `CalibrationOverlay`, header meter `onClick` *(r3)* | Suggests gain, pitch and trigger gates, and the expression range. It now ignores DC offset (round-3 fix). |
| F46 | Audio-device selection, buffer advice | N/A | host (FL Studio) audio settings; JUCE Standalone device dialog | |
| F47 | Latency "below audible" (10–12 ms) | Partial | `Engine::latencySamples()`; `reportLatency` (PDC), `capLatencyComp` | Triggers: 12 ms by default, 8 ms minimum. Pitch: 33 ms analysis window (60 Hz lower limit) plus note stability. Realism onsets land 12–35 ms after the voice onset once the window is compensated. |
| F48 | Dynamic mics preferred, room noise hurts | Done | `CalibrationResult::noiseFlatness`, "Too noisy" message; DC blocking | Realism confirms it. The condenser-in-room case (DRR 3 dB) drops pitch F1@50 to 0.47, against 0.68 with a dynamic mic. |
| F49 | Built-in sounds for auditioning | Done | `PreviewSynth` (`monitor`, `previewLevel`) | |
| F50 | In-app Learn space | Missing | only `docs/fl-studio-setup.md` and tooltips | |
| F51 | Instruments as input | Partial | Engine works on any monophonic source | The pitch range is fixed at 60–1200 Hz. `PitchTracker::setRange` exists but is not exposed, and there is no instrument preset (Vochlea advises low stickiness). |
| F52 | Platform / activation | Better | VST3 / Standalone (+AU), no online activation | |
| F53 | DubBox (warp, BPM detection, loops, packs) | N/A | separate Vochlea product | Some overlap: capture quantise (`quantiseNotes`) and SMF export. There is no voice warping, BPM detection or looping. |

## Remaining gaps, prioritised

1. **Pitch note segmentation under real singing (F12/F13/F48, pain point 1).** Realism F1 with 50 ms onset tolerance is 0.66 overall, against 0.88 with only the timing relaxed to 100 ms. The main losses:
   - **Legato changes land late.** They arrive 30–50 ms after the glide midpoint, caused by hysteresis plus `minNoteMs`.
   - **Scooped onsets produce a short transitional neighbour note.** This happens when the neighbour is a semitone away in the key.
   - **Reverberant rooms cause sub-harmonic errors.** The previous note's tail mixes with the new note and YIN locks onto their common period (e.g. f0/3 for a fourth).

   Suggested work:
   - A pitch-continuity prior or a relative gate on reverb tails in the tracker.
   - A capture-side merge of transitional notes into the following note (F09).
   - An optional onset-settle delay for scoops.
2. **Pitch latency (F47) and instrument range (F51).** Expose `setRange` as a voice/instrument range, for example 80–1000 Hz, which shortens the window to about 25 ms. Add a "low latency" profile.
3. **Triggers while singing (F34).** With pitch and triggers on together, sung syllables fired 18 triggers for 16 notes at the default `minMatch` of 0.3. Options:
   - Suppress triggers while the pitch tracker reports a stable voiced note.
   - Add a "reject" slot trained on the user's singing.
4. **Quiet ghost hits after accents.** At the default sensitivity of 0.5, 10 of 32 hits at −18 dB were missed when they followed +18 dB hits. Sensitivity 1.0 brings accuracy back to 95.8 %, but too much sensitivity in a noisy room causes false triggers (8 at 0.7). Calibration could suggest the sensitivity, not only the gate.
5. **IntelliBend anchor follows stickiness (F22).**
6. **In-app Learn / onboarding (F50).** Add short guided pages or a first-run checklist: calibration, one trigger, key.
7. **Auto Key as default for new profiles (F20).** This is a product decision. Dubler defaults to on.
8. **Breath and noise robustness.** Loud breathing ("hhh", −10 dBFS peak) still produced 3 false notes in 1.8 s, down from 9 in an earlier synthesiser run before the round-3 onset-confidence fix.
9. Nice to have: a "suggested chords" list per degree (F27), and re-training a slot from mis-hits (pain point 3).
