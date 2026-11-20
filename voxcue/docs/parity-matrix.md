# VoxCue vs. Dubler 2: parity matrix

Compiled at round 3 (2026-11-20) against every row of [dubler2-feature-spec.md](dubler2-feature-spec.md). Updated at round 4 (core only: pitch timing, voice range presets, triggers vs. singing, calibration-suggested trigger sensitivity, IntelliBend anchor, instrument range).

**How it was judged.** Core status comes from `core/` and its tests. Plugin status comes from reading `plugin/Source/*` as it stands at the end of round 3. The plugin was not built or run for this review. The round-3 UI items (chord preset/channel/follow, custom-scale editing, sing in notes, auto-key UI, stickiness, bend target, per-slot velocity, training feedback, CC ranges with MAP learn, calibration wizard) are all present in `PluginEditor.h/.cpp` and wired to parameters in `ParamIDs.h` / `PluginProcessor.cpp`. They are therefore marked Done and tagged *(r3)*. None needed the "In progress (round 3)" status. Measured quality figures come from `tests/test_realism.cpp`.

**Round 4.** Only `core/`, `tests/` and `tools/` changed. Rows changed by round 4 are tagged *(r4)*. Where a round-4 feature still needs a plugin control, the row says so and has the status **In progress (round 4)**.

Status values:

- **Done**: equivalent behaviour.
- **Better**: equivalent, and it removes a documented Dubler limitation.
- **Partial**: part of the behaviour is missing.
- **Missing**: not implemented.
- **N/A**: does not apply to an in-host plugin.
- **In progress (round 4)**: done in the core, waiting for its plugin control.

## Summary

| Status | Count | Rows |
|---|---|---|
| Done | 39 | F02 F03 F06 F08 F09 F11 F12 F14–F29 F31–F39 F41–F45 F48 F49 |
| Better | 9 | F01 F04 F05 F07 F10 F13 F30 F40 F52 |
| In progress (round 4) | 1 | F51 |
| Partial | 1 | F47 |
| Missing | 1 | F50 |
| N/A | 2 | F46 F53 |

**Score: 48 of 53 rows are Done or Better (91 %; round 3: 47, 89 %).** Leaving out the two N/A rows, the score is 48 of 51 (94 %). F51 becomes Done once the plugin exposes `Engine::voiceRange`, which makes it 49 of 53 (92 %), or 49 of 51 (96 %).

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
| F12 | Monophonic pitch → nearest allowed note, with pitch display | Done | `PitchTracker` (streaming YIN), `NoteTracker`; `NoteDisplay` + `KeyboardStrip` on Play | Shows a keyboard strip with the sung-pitch marker, not a wheel. *(r4)* Glide commit (`NoteSettings::glideDetect`) and scoop wait (`scoopBiasCents`). Realism F1@50 is now 0.81 in total (round 3: 0.66) with 62 ghost notes (63) and 2 octave errors (2). |
| F13 | Stickiness | Better | `NoteSettings::stickiness` → hysteresis + min note (`stickinessToHysteresisCents/MinNoteMs`); `stickiness`, `pitchAdvanced`, `onsetMs`, `hysteresis`, `minNoteMs` params *(r3)* | A single knob by default. Advanced mode splits onset speed from hold (pain point 2). Realism test: stickiness 0 raises recall to 0.95 but gives 27 ghost notes in 40 (round 3: 30). |
| F14 | Input level / sensitivity | Done | `Engine::inputGainDb` (`inputGain`), `noteGate`, `minConfidence` | Calibration (F45) sets it. |
| F15 | Automatic octave + octave shift | Done | absolute pitch tracking; `NoteSettings::octaveShift` −3..+3 | |
| F16 | Always key-restricted, Chromatic = unrestricted | Done | `snapToScale`, `NoteSettings::keyLock` | There is also a key-lock off switch. |
| F17 | ~15 built-in scales | Done | `vox::Scale` (15 built-ins + Custom), `scaleName` | |
| F18 | Custom scales via keyboard/dots | Done | `NoteSettings::customMask`, `KeyboardStrip::onToggle`, `toggleCustomNote` *(r3)* | |
| F19 | Sing in notes + suggested key | Done | `NoteCollector`, `Engine::applyCollectedNotes`; Key tab "Sing in notes" / Apply / suggestion *(r3)* | |
| F20 | Auto key detect, re-run | Done | `KeyDetector`, `Engine::autoKey` / `redetectKey`; Key-tab status, threshold, Re-detect *(r3)* | Off by default for new profiles. Dubler makes it the default. |
| F21 | Pitch bend with range | Done | `NoteSettings::bend`, `bendRangeSemis` (1..24) | |
| F22 | IntelliBend (anchored near note centre) | Done | `BendMode::Assisted` (soft-knee dead zone, 40 ms smoothing), `stickinessToAssistDeadZone` *(r4)* | The anchor follows Stickiness when it is set (≥ 0), as in Dubler: the dead zone is 0.10 / 0.30 / 0.55 semitones at stickiness 0 / 0.5 / 1. When stickiness is unset (< 0) it stays at the fixed 0.30. At +25 cents the bend is 877 / 415 / 168 (exact: 1024). The plugin's Stickiness knob drives it with no plugin change. |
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
| F34 | User-trained triggers alongside pitch | Done | `TriggerEngine` (onset + MFCC + k-NN) | Realism test: 100 % on dry 4-sound beatbox and 95.8 % in a reverberant room. *(r4)* `TriggerSettings::ignoreSung` (default on) ignores onsets during and up to 300 ms after a stable sung tone, unless they are a clear percussive transient. Sung syllables now fire 2 triggers on 16 notes (round 3: 18), with beatbox accuracy unchanged in every scenario. The plugin needs a toggle (see gap 3). |
| F35 | ~12 repetitions per pass | Done | `armTraining`, `examplesPerPass` (`trigPerPass`) *(r3)*, `examplesThisPass` progress | |
| F36 | Up to 8 slots | Done | `kMaxTriggerSlots = 8` | |
| F37 | Per-trigger note, first = 36 | Done | `TriggerSlot::note`, `slotNNote` | |
| F38 | Velocity follows force, per-trigger fixed | Done | `TriggerSlot::dynamicVelocity/fixedVelocity`, `slotNDynVel/Vel` *(r3)* | Realism: mean velocity 53 / 103 / 127 at −18 / 0 / +18 dB. |
| F39 | Trigger sensitivity | Done | `TriggerSettings::sensitivity` (onset ratio + velocity curve); `CalibrationResult::suggestedTriggerSensitivity` *(r4)* | Calibration now suggests the sensitivity from the measured dynamic range, capped in noise. In the realism test, calibrating with soft, normal and loud hits gives 1.00 and 94.8 % accuracy on the ±18 dB take (default: 89.6 %). |
| F40 | Closest-match classifier | Better | k-NN with `minMatch`; `consistency`, `confusion`, `mostConfusedWith`, `lastConfidence`; pad meters *(r3)* | Shows confidence and confusion, which addresses pain point 3. |
| F41 | Triggers captured | Done | capture mode Triggers / All | |
| F42 | A / E / O + ENV dials → CC | Done | `ExpressionEngine` (LPC formants + envelope) | Realism: target vowel dominates in 16 of 16 cases (male/female, dry/room). /i/ folds into E and /u/ into O. |
| F43 | Per-dial CC, range, on/off | Done | `DialSettings` (`envOn/aOn/…`, `envCC/ccA/…`, `*Min/*Max`) *(r3)* | Defaults: CC 11 / 20 / 21 / 22. |
| F44 | MAP / MIDI-learn helper | Done | `ExpressionEngine::requestLearn` (1 s sweep, others muted); MAP buttons *(r3)* | |
| F45 | Mic calibration, re-run from input meter | Done | `vox::Calibrator` (noise 2 s + voice 4 s), `CalibrationOverlay`, header meter `onClick` *(r3)* | Suggests gain, pitch and trigger gates, and the expression range. It now ignores DC offset (round-3 fix). *(r4)* Also reports `voiceDynamicRangeDb` and `eventCount`, and suggests the trigger sensitivity. |
| F46 | Audio-device selection, buffer advice | N/A | host (FL Studio) audio settings; JUCE Standalone device dialog | |
| F47 | Latency "below audible" (10–12 ms) | Partial | `Engine::latencySamples()`, `Engine::voiceRange` *(r4)*; `reportLatency` (PDC), `capLatencyComp` | Triggers: 12 ms by default, 8 ms minimum. Pitch analysis window by range at 48 kHz: Full 33.4 ms, Bass 30.8, Baritone 25.0, Tenor 20.0, Alto 16.7, Soprano 13.4, Instrument 50.0. In realism, the mean live onset (no delay compensation) is 50.5 ms with Full and 41.3 ms with the matching preset; for soprano it is 41.7 → 28.5 ms. It is still above 10–12 ms. |
| F48 | Dynamic mics preferred, room noise hurts | Done | `CalibrationResult::noiseFlatness`, "Too noisy" message; DC blocking | Realism confirms it. The condenser-in-room case (DRR 3 dB) drops pitch F1@50 to 0.64, against 0.82 with a dynamic mic (round 3: 0.47 and 0.68). |
| F49 | Built-in sounds for auditioning | Done | `PreviewSynth` (`monitor`, `previewLevel`) | |
| F50 | In-app Learn space | Missing | only `docs/fl-studio-setup.md` and tooltips | |
| F51 | Instruments as input | In progress (round 4) | `VoiceRange` presets: `Engine::voiceRange`, `PitchTracker::setVoiceRange`, `NoteTracker::instrumentMode`, `Engine::defaultStickiness` *(r4)* | `VoiceRange::Instrument` covers 40–2000 Hz, uses stickiness 0.25 when stickiness is unset, and has no scoop wait. In realism, a plucked bass at 41–110 Hz scores F1 1.00 (Full range: 0.84) and a bowed lead at 196–880 Hz scores 0.90 (Full: 0.88). Plugin: a range selector still needs to be added (CLI: `--range`). |
| F52 | Platform / activation | Better | VST3 / Standalone (+AU), no online activation | |
| F53 | DubBox (warp, BPM detection, loops, packs) | N/A | separate Vochlea product | Some overlap: capture quantise (`quantiseNotes`) and SMF export. There is no voice warping, BPM detection or looping. |

## Remaining gaps, prioritised

Round 4 worked on gaps 1–5 of round 3. Measurements are from `tests/test_realism.cpp`.

1. **Pitch note segmentation in reverberant rooms (F12/F48).**
   - *Closed in round 4: legato lag and scoop neighbours.* Total F1@50 rose from 0.66 to 0.81 and F1@100 stayed at 0.89. Ghost notes went from 63 to 62 and octave errors stayed at 2.
     - A glide commit fires as soon as a continuous glide is within 0.4 semitones of the new note centre and its 20 ms extrapolation still lands there. This replaced the 35 ms `minNoteMs` wait. Legato changes now land 27 ms after the glide midpoint instead of 49 ms.
     - A scoop wait applies a 25-cent upward bias at note onset, decaying over 40 ms. A note that only the bias selects is never sent.
   - *Still open:* reverberant rooms. Condenser-in-room F1@50 is 0.64 and the female "everything" case is 0.64. The previous note's tail mixes with the new note. A level-envelope "tail" rule was tried: when the held note had fallen 6–15 dB below its peak and rose again, the next change used onset rules. It was reverted: it gained 3 matches but added 3–5 octave errors and more ghost notes.
   - *Still open:* sub-harmonic picks in the tail, and a capture-side merge of transitional notes (F09).
2. **Pitch latency (F47).** Voice range presets shorten the window to 13–31 ms *(r4)*. Full still uses 33 ms, plus note stability.
   - With a preset, F1@50 measured with delay compensation is a little lower: 0.77 in total against 0.81. Notes come out sooner live, but less of that gain shows once the shorter window is compensated. F1@100 rises to 0.90.
   - Next steps: a "low latency" profile with preset plus lower `onsetMs`, and an adaptive window that shortens once a note is voiced.
   - Plugin: add a range selector and re-report PDC when it changes.
3. **Triggers while singing (F34).** *Mostly closed in round 4* by `ignoreSung`.
   - Plugin: add an on/off toggle.
   - Cost: a normal-level hit less than about 300 ms after a sustained sung note is also ignored. At a 150 ms gap, 5 of 12 hits are kept; at 450 ms, 12 of 12. Accented hits (12 dB or more above the voice) always pass.
   - A steady tonal background in 70–1100 Hz mutes triggers.
   - Triggers alone (pitch off) now cost about 7.5 ms of CPU per second of audio for the internal pitch tracker, against 0.75 ms before.
   - A "reject" slot trained on the user's singing remains an option.
4. **Calibration in hum-dominated rooms (F45).** The sensitivity suggestion is done *(r4)*. However, the trigger gate rule (at least noise + 6 dB) sets −33 dB in the reverb + hum room, which costs soft hits: 69.8 % accuracy, against 79.2 % uncalibrated. A gate tied to the softest calibration events was tried. It changed nothing, because the floor is the noise + 6 dB bound. The real fix is probably in the onset detector: the gate is compared at the moment the onset ratio is crossed, early in the attack.
5. **In-app Learn / onboarding (F50).** Add short guided pages or a first-run checklist: calibration (ask for soft and loud hits so that the sensitivity suggestion works), one trigger, key, and voice range.
6. **Auto Key as default for new profiles (F20).** This is a product decision. Dubler defaults to on.
7. **Breath and noise robustness.** Loud breathing ("hhh", −10 dBFS peak) still produces 3 false notes in 1.8 s.
8. Nice to have:
   - a "suggested chords" list per degree (F27);
   - re-training a slot from mis-hits (pain point 3);
   - a separate higher-register instrument preset (the Instrument window is 50 ms because it reaches 40 Hz; a lead instrument can use the Alto or Soprano range with low stickiness).

### Round-4 API additions (for the plugin)

| Where | Addition | Default / note |
|---|---|---|
| `PitchTracker.h` | `enum class VoiceRange { Full, Bass, Baritone, Tenor, Alto, Soprano, Instrument }`, `kNumVoiceRanges`, `voiceRangeHz()`, `voiceRangeName()` | |
| `PitchTracker` | `setVoiceRange(VoiceRange)`, `voiceRange()`, `static latencySamplesFor(VoiceRange, double sr)` | Full. `setRange` and `setVoiceRange` no longer allocate. |
| `Engine` | `VoiceRange voiceRange`, `static float defaultStickiness(VoiceRange)` | Full. Applied in `prepare()` and on the next `process()`. `latencySamples()` follows at once. |
| `NoteSettings` | `bool glideDetect`, `float scoopBiasCents` | true, 25 |
| `NoteTracker` | `bool instrumentMode` (runtime, set by the Engine), `kInstrumentStickiness`, `stickinessToAssistDeadZone()` | false, 0.25 |
| `TriggerSettings` | `bool ignoreSung` | true |
| `TriggerEngine` | `process(x, n, out, const std::vector<PitchTracker::Estimate>*)`, `sungSuppressed()` | The 3-argument `process` is unchanged. |
| `CalibrationResult` | `suggestedTriggerSensitivity`, `voiceDynamicRangeDb`, `eventCount` | 0.5, 0, 0 |
