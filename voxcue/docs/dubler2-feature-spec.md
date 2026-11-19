# Dubler 2: Behavioural Feature Specification (clean-room reference for VoxCue)

Compiled 2026-11-19 from public sources only: Vochlea "Learn"/tutorial/blog pages, magazine reviews, and retailer listings. Everything below is a paraphrase of documented behaviour. No Dubler binaries, installers, models or assets were inspected.

**Research limitation:** this session could not fetch pages directly, because vochlea.com, musictech.net, attackmagazine.com and producerhive.com were all outside the network allow-list. All findings come from search-engine summaries and snippets of the listed pages. Each row's Confidence reflects this:

- **High**: a Vochlea page states it, or several independent sources agree.
- **Med**: a single review, or the snippet was partial.
- **Low**: inferred, secondary, or contradicted elsewhere.

Before relying on a Med or Low row, re-check it against the source page.

## 1. Overview

Dubler 2 (Vochlea, launched October 2021) is a **standalone desktop application** for macOS and Windows. It converts a live microphone signal into MIDI in real time. It does not run as an instrument plugin inside the DAW. Instead, it publishes a **virtual MIDI port** that the DAW selects as a MIDI input. A separate companion **"MIDI Capture" VST3/AU instrument plugin** records and cleans up what Dubler sends, then lets you drag it out as clips.

The app is organised into tabs: **Play, Train, Key, Chords, Assign**, plus a **Learn** space added in v2.0.14. Its four functional areas are:

1. **Pitch**: monophonic voice-to-note conversion, key-restricted, with pitch bend.
2. **Triggers**: user-trained percussive sounds mapped to MIDI notes.
3. **Chords**: chords generated from the sung note and the active key.
4. **Control dials**: A/E/O vowel-likeness and an ENV (level) dial, each output as a MIDI CC.

All of this setup, including trained triggers, is saved per **Profile**. Dubler 2 works with any microphone after a calibration step, and Vochlea recommends a dynamic mic.

Reviewers broadly agree that triggers and beatboxing work well. Pitch-to-MIDI needs an accurate singer and careful tuning of "Stickiness", and the output often needs editing.

**VoxCue difference to note:** VoxCue is planned as an FL Studio plugin. Dubler's split between a standalone app and a virtual MIDI port is itself a known source of user friction (see F04, F05 and the pain points), so an in-host design is already an improvement.

## 2. Feature checklist

| ID | Area | Feature (behaviour in our words) | Details / parameters | Confidence | Source URL(s) |
|---|---|---|---|---|---|
| F01 | Architecture | Standalone desktop app that turns live mic input into MIDI in real time | Software-only since Dubler 2; works with any mic after calibration. "Rebuilt engine" marketed as very light on CPU. macOS and Windows. | High | https://vochlea.com/blog/whats-new-with-dubler-2 ; https://www.engadget.com/dubler-2-can-turn-any-microphone-into-a-midi-controller-090002585.html |
| F02 | Architecture / UI | Tab-based UI: Play (performance view), Train (triggers), Key, Chords, Assign (routing/bend/CC), Learn (tutorial videos) | Play combines pitch wheel, trigger pads, key, chords and dials. One review counts five tabs; Learn was added in v2.0.14. | Med | https://vochlea.com/blog/dubler-v2-0-14 ; https://www.soundonsound.com/reviews/vochlea-dubler-2 ; https://www.bonedo.de/artikel/vochlea-music-dubler-2-test/ |
| F03 | Profiles | Profiles store everything: trained triggers, key settings, pitch-bend settings, chord configuration, MIDI/CC mapping | Save, Duplicate (edit a copy without touching the original), and a Home/profile-selection page. Intended use: one profile per song, live set, mic or user. | High | https://vochlea.com/blog/10-tips-for-getting-started-with-dubler-2 ; https://www.soundonsound.com/reviews/vochlea-dubler-2 |
| F04 | DAW I/O | Sends MIDI to the DAW through a virtual MIDI port that Dubler itself provides | A "Virtual MIDI driver" toggle in Dubler's audio-device settings must be on, or the DAW won't see Dubler as an input. Windows 11 MIDI Services issue: workaround is to launch Dubler before the DAW. | High | https://vochlea.com/learn/dubler-not-showing-as-a-midi-input ; https://vochlea.com/learn/live-midi-not-working-on-windows-11 |
| F05 | DAW I/O (FL Studio) | FL Studio setup: in MIDI Settings, select the Dubler 2 input, set controller type to "(generic controller)" and enable it. Then route it to a channel. | ASIO4ALL recommended if the interface has no native ASIO. MIDI Capture fails if "FL Studio ASIO" is the selected audio device. Buffer should match between apps. | High | https://vochlea.com/learn/setting-up-with-fl-studio |
| F06 | DAW I/O | Separate MIDI channels per section. Defaults: pitch on ch 1, triggers on ch 10. Chords can be split onto their own channel. | Channels are changed in the Assign tab. In the DAW, each track listens on the matching channel, or "all channels" to get both. | High | https://vochlea.com/learn/setting-up-with-bitwig ; https://vochlea.com/learn/chords ; https://vochlea.com/learn/setting-up-with-logic-pro-x |
| F07 | MIDI Capture plugin | Companion VST3/AU plugin, loaded as an instrument (not an effect), records whatever Dubler sends | Needs Dubler running and connected. Syncs to the host's BPM at record start. Remains armed between takes (from 2.2.0). | High | https://vochlea.com/learn/midi-capture ; https://vochlea.com/blog/the-midi-capture-companion-plugin-reborn |
| F08 | MIDI Capture plugin | Clip History: each take is kept as a clip and can be dragged onto any DAW MIDI track | Drag and drop. The DAW may offer to import tempo, which you can decline. | High | https://vochlea.com/blog/the-midi-capture-companion-plugin-reborn ; https://www.soundonsound.com/news/vochlea-update-dubler-2 |
| F09 | MIDI Capture plugin | Post-take clean-up that removes short "ghost" notes and transitional notes between pitches | Algorithm improved in 2.2.0 ("more accurate, cleaner MIDI"). Also cleans recorded triggers. | High | https://vochlea.com/blog/the-midi-capture-companion-plugin-reborn |
| F10 | MIDI Capture plugin | Re-keys a captured take: suggests the closest-matching key for the idea and lets you choose between it and the original Dubler key | Recording is blocked while Dubler is in Auto Key Detect; a key must be set first. | High | https://vochlea.com/learn/midi-capture ; https://vochlea.com/blog/the-midi-capture-companion-plugin-reborn |
| F11 | MIDI Capture plugin | Capture modes: monophonic pitch, chords (from v2.1.3), triggers (from 2.2.0). Switched with icons in the plugin's corners. | Chord capture requires chords to be enabled in Dubler. | High | https://vochlea.com/blog/dubler-v2-1-3-midi-capture-update ; https://vochlea.com/blog/the-midi-capture-companion-plugin-reborn |
| F12 | Pitch | Monophonic pitch tracking, converted to MIDI note-on/off for the nearest allowed note | Shown on a central "pitch wheel" in the Play tab, which displays both the sung pitch and the note being sent. Live feedback can be toggled. | High | https://vochlea.com/learn/using-pitch ; https://vochlea.com/learn/pitch-and-control-settings |
| F13 | Pitch | "Stickiness": how close the voice must get to a new note before output switches to it (hysteresis / note-hold) | High = notes hold easily but are hard to leave. Low = very responsive but jittery. Reviewers describe it as a trade-off between timing accuracy and pitch stability. SOS likens it to a sustain/release smoothing control. | High | https://vochlea.com/learn/pitch-and-control-settings ; https://musictech.net/reviews/software-instruments/vochlea-dubler-2-review/ ; https://www.soundonsound.com/reviews/vochlea-dubler-2 |
| F14 | Pitch | Input Level / sensitivity control used, alongside stickiness, to improve pitch accuracy | Reached from the pitch wheel or the right-hand panel. Exact range unknown. | Med | https://vochlea.com/learn/pitch-and-control-settings |
| F15 | Pitch | Automatic octave detection plus an Octave Shift for the output | E.g. sing an octave up and output bass an octave down. Output octave is set at the bottom right of the Play tab. Range unknown. | High | https://vochlea.com/learn/using-pitch |
| F16 | Pitch / Key | Always key-restricted: an out-of-key sung note is snapped to the nearest in-key note | A key restriction is always active. "Chromatic" works as the unrestricted option. | High | https://vochlea.com/learn/restricting-the-key ; https://vochlea.com/learn/tips-for-pitch-to-midi |
| F17 | Key | Manual key: pick a root plus a scale from about 15 built-in scales (chromatic, modes, pentatonics, whole-tone, etc.) | Review count: "15 scales". Our brief said 14; the exact list was not found (see Unknowns). Pitch-wheel dots show which notes are in key. | Med | https://www.attackmagazine.com/reviews/gear-software/dubler2-your-voice-to-midi/ ; https://vochlea.com/learn/key-fixing-and-chords |
| F18 | Key | Custom scales: add or remove individual notes using the on-screen keyboard or pitch-wheel dots | Custom sets without a matching standard scale disable Chords (F29). | High | https://vochlea.com/learn/restricting-the-key |
| F19 | Key | Vocal Note Detector / "Sing in Notes" (note collector): sing the melody and the notes you used become the allowed set | Activated by the detection icon above the keyboard; the wheel shows a "radar" animation. Also offers a list of matching keys ("suggested key"). | High | https://vochlea.com/learn/restricting-the-key ; https://edm.com/gear-tech/innovative-music-production-tool-dubler-2-voice-midi-real-time/ |
| F20 | Key | Auto Key Detect (v2.0.12, July 2023): the default for new profiles. Listens while you sing and locks to the closest full scale. Can be re-run from the Play-tab key dropdown. | Vochlea advises singing the melody a couple of times. Toggle in the key section of control settings. Previously C major was the default. Key-tab detection algorithm and visualisation updated. | High | https://vochlea.com/blog/dubler-v2-0-12 ; https://vochlea.com/learn/restricting-the-key |
| F21 | Pitch bend | Pitch bend output, like a keyboard pitch wheel, with a user-set bend range in semitones | Range is roughly 1 to 12 semitones (secondary source). Must match the receiving synth's bend range. Example: range 2 from C reaches D before a new note triggers. | High (behaviour) / Med (1–12 range) | https://vochlea.com/learn/pitch-and-control-settings ; https://vochlea.com/learn/using-pitch |
| F22 | Pitch bend | IntelliBend mode: bend switches off while you sit near a note centre, so you are "anchored", but bends into and out of notes still pass through | Anchor strength follows the Play-tab Stickiness. Selected in the Assign tab. | High | https://vochlea.com/learn/using-pitch |
| F23 | Pitch bend | TruBend mode: continuous bend that follows the voice closely (more literal, more precise) | Selected in the Assign tab. | High | https://vochlea.com/learn/using-pitch |
| F24 | Pitch bend | Bend can be enabled independently for melody, chords, both or neither | Chords can bend independently of the sung root note. | Med | https://vochlea.com/learn/using-pitch ; https://www.soundonsound.com/reviews/vochlea-dubler-2 |
| F25 | Pitch | 12-TET only. Microtonal use requires DAW retuning or pitch bend; no per-note tuning tables. | Third-party article. | Med | https://pear-beige-sfbj.squarespace.com/news-large/using-alternate-tunings-with-vochleas-dubler-2 |
| F26 | Chords | Chord generator: each sung note produces a chord derived from the active key's diatonic harmony | Toggled on and off in the Play tab. | High | https://vochlea.com/learn/chords ; https://vochlea.com/learn/key-fixing-and-chords |
| F27 | Chords | Per-degree chord mapping: each in-key note shows its assigned chord, which can be changed via a dropdown or "suggested chords" | Mapping depends on the current key restriction and chord preset. | High | https://vochlea.com/learn/chords |
| F28 | Chords | Chord mapping presets ("palettes"): Triads is the baseline; common keys also get extra presets such as "Pop Basic" and "Pop Advanced" | Upgrade page markets "advanced chord presets" and "custom chords". A German review says custom chord *types* (new qualities) can't be defined. | Med | https://vochlea.com/learn/chords ; https://www.vochlea.com/products/upgrade ; https://www.bonedo.de/artikel/vochlea-music-dubler-2-test/ |
| F29 | Chords | Chords need a recognised scale. A custom note set without a corresponding suggested scale disables chords. | | High | https://vochlea.com/learn/restricting-the-key |
| F30 | Chords | Voicing presets that change note spread. Named modes: Block, Cluster, Spread. Spread distributes chord tones across four octave ranges. | No explicit "inversion" control found. | Med | https://www.bonedo.de/artikel/vochlea-music-dubler-2-test/ ; https://vochlea.com/blog/6-techniques-for-orchestral-compositions-with-dubler-2 |
| F31 | Chords | Follow: on means the chord tracks the sung octave; off means a fixed octave set by a Shift value | | High | https://vochlea.com/learn/chords |
| F32 | Chords | Root Note Bassline toggle adds the sung root below the chord, giving five octave ranges with Spread | | High | https://vochlea.com/learn/chords ; https://vochlea.com/blog/6-techniques-for-orchestral-compositions-with-dubler-2 |
| F33 | Chords | Melody note and chord can play together on separate MIDI channels | Configured in the Assign tab. | High | https://vochlea.com/learn/chords |
| F34 | Triggers | User-trained percussive triggers (beatbox, clicks, claps, any sound) that fire MIDI notes; no beatboxing skill required | Trained in the Train tab and shown as pads in Play. Works alongside pitch at the same time on a separate channel (F06). | High | https://vochlea.com/learn/how-to-add-triggers-dubler-2 ; https://www.soundonsound.com/reviews/vochlea-dubler-2 |
| F35 | Triggers | Training workflow: record up to about 12 repetitions of a sound in one pass, then move to the next | Reviewers call it streamlined, with good visual feedback during training. | High | https://musictech.net/reviews/software-instruments/vochlea-dubler-2-review/ ; https://www.soundonsound.com/reviews/vochlea-dubler-2 |
| F36 | Triggers | Trigger slot count: one review says up to 8 pads per profile; no Vochlea page confirmed it. Added with a "+" button. | Reviewers find mis-triggers rise beyond about 3 to 5 distinct sounds. | Med (8) | https://vochlea.com/learn/how-to-add-triggers-dubler-2 ; https://musictech.net/reviews/software-instruments/vochlea-dubler-2-review/ |
| F37 | Triggers | Per-trigger MIDI note mapping. The first trigger defaults to note 36 (C1); others are changed via a dropdown. | | High | https://vochlea.com/learn/how-to-add-triggers-dubler-2 |
| F38 | Triggers | Velocity follows how hard the sound is made; velocity can be switched off per trigger (fixed velocity) | | High | https://vochlea.com/learn/how-to-add-triggers-dubler-2 |
| F39 | Triggers | Trigger Sensitivity: higher means more velocity nuance and more response to subtle sounds; lower means more consistent velocity but harder to play fast, complex beats | Also used as a fix for detection problems. | High | https://vochlea.com/learn/tips-for-triggers ; https://producerhive.com/?p=24425 |
| F40 | Triggers | The classifier picks the closest-matching trained sound. Similar sounds confuse it, so Vochlea advises distinct sounds and training at performance volume. | No user-visible "match score" display confirmed. | Med | https://vochlea.com/learn/tips-for-triggers |
| F41 | Triggers / MIDI Capture | Triggers can be captured while recording (update news) | | Med | https://www.soundonsound.com/news/vochlea-update-dubler-2 |
| F42 | Control dials | Four control dials: AAA, EEE, OOO (how closely the voice matches each vowel) and ENV (voice intensity/level). Each outputs a MIDI CC continuously. | Vochlea suggests mapping ENV to instrument volume and vowels to filters/effects. | High | https://vochlea.com/learn/control-dials ; https://vochlea.com/learn/vowels-and-envelope ; https://musictech.net/reviews/software-instruments/vochlea-dubler-2-review/ |
| F43 | Control dials | Per-dial configuration in the Assign tab: CC number, output range, CC on/off | Defaults have a CC assigned (+/- to change); the default numbers were not found. | Med | https://vochlea.com/learn/control-dials |
| F44 | Control dials | MIDI-learn helper: a MAP button sends only that dial's CC, so the DAW's learn mode grabs the right control | Documented for Dubler 1; Dubler 2 equivalent presumed. | Low | https://vochlea.com/learn/control-dials |
| F45 | Calibration | Mic calibration routine for any input. Re-run by clicking the input meter (top right). Vochlea recommends regular recalibration. | The Dubler USB mic ships pre-calibrated. Details of the steps (noise floor, level) not public in snippets. | High (exists) / Low (internals) | https://vochlea.com/learn/calibrating-your-mic-on-windows ; https://vochlea.com/learn/calibrating-your-mic-on-mac ; https://vochlea.com/tutorials/Recalibrating%20your%20own%20mic |
| F46 | Audio setup | Audio-device selection inside Dubler. Buffer of 128 samples or lower recommended. Windows: native/multi-client ASIO recommended, ASIO4ALL as fallback; generic MME/Realtek drivers are unsuitable. | | High | https://vochlea.com/learn/latency-2 ; https://vochlea.com/specs |
| F47 | Latency | Marketing: latency "below the audible range"; one secondary source quotes 10–12 ms for the Studio Kit. Real-world latency depends on mic, interface and buffer. | Engadget: near-zero with the Vochlea mic; more noticeable with an SM57/58 through an interface. | Med | https://www.vochlea.com/faq ; https://adsrsounds.com/news/dubler-studio-converts-your-vocals-into-midi ; https://www.engadget.com/dubler-2-can-turn-any-microphone-into-a-midi-controller-090002585.html |
| F48 | Input | Optimised for low-sensitivity dynamic mics. Condensers pick up room noise that hurts detection. | | High | https://www.attackmagazine.com/reviews/gear-software/dubler2-your-voice-to-midi/ ; https://vochlea.com/learn/calibrating-your-mic-on-mac |
| F49 | Sounds | Built-in sounds/presets, so you can audition without a DAW. A "Pure" preset was added in v2.0.14. | Nature of the built-in sound engine unknown. | Low | https://vochlea.com/blog/dubler-v2-0-14 ; https://musictech.net/reviews/software-instruments/vochlea-dubler-2-review/ |
| F50 | Onboarding | In-app Learn space with video tutorials (melodies, drums, chord progressions) | v2.0.14. | High | https://vochlea.com/blog/dubler-v2-0-14 |
| F51 | Instrument input | Non-vocal monophonic instruments can drive pitch-to-MIDI; Vochlea advises mid-to-low Stickiness for responsiveness | | Med | https://vochlea.com/blog/instrument-to-midi-with-dubler-2 |
| F52 | Platform | Requirements: macOS/Windows, Intel i5 or better, 8 GB RAM, about 100 MB disk; internet needed for install/activation | macOS minimum given as 10.13 or 10.14 depending on source. | Med | https://vochlea.com/specs ; https://www.thomannmusic.com/vochlea_dubler_2.htm |
| F53 | Ecosystem (2026) | DubBox (mid-2026): separate standalone beatbox-to-drum-loop app with up to 8 trained vocal sounds per project mapped to samples. Features: "Voice Warping" (time-stretches the whole take to the grid), auto BPM detection, loop/overdub, 10 sample packs, audio and MIDI export. | Not part of Dubler 2, but shows Vochlea's direction (offline quantise/warp). | Med | https://www.musicradar.com/music-tech/beatbox-your-ideas-into-reality-with-vochleas-dubbox-an-app-that-converts-your-voice-into-drum-loops ; https://mixdownmag.com.au/news/dubbox-a-standalone-app-that-plays-real-drums-from-beatboxing/ ; https://www.soundonsound.com/news/vochlea-announce-dubbox |

### Version history (public)

| Version | Date | Changes |
|---|---|---|
| 2.0 launch | Oct 2021 | Software-only, any mic via calibration, new tabbed UI, more scales, custom chords, bend modes, CPU improvements |
| v2.0.12 | Jul 2023 | Auto Key Detect in the Play tab; Key tab redesign |
| v2.0.14 | 2023 | Learn space; "Pure" preset |
| v2.1.3 | Aug 2023 | MIDI Capture records chords |
| 2.2.0 | Nov 2023 | MIDI Capture rework: key suggestion, triggers capture, Clip History, stays armed, better cleaning |
| 2.2.1 | after 2.2.0 | Mentioned by SOS; details not found |

No Dubler 2 core-app changelog for 2024–2026 was found. Vochlea's 2025–2026 releases are the separate products Dubnote (iOS, 2025) and DubBox (2026).

## 3. Unknowns (could not confirm)

- **Exact scale list and count.** Reviews say 15 scales; our brief says 14. We found only the categories: chromatic, modal, pentatonic, whole-tone, custom.
- **Exact trigger slot limit.** One review says 8 per profile; no Vochlea page confirmed it in the snippets.
- **"15 seconds" training figure.** Not found. Sources describe training as up to about 12 repetitions per sound.
- **Default CC numbers** for AAA/EEE/OOO/ENV, and whether any **smoothing/lag** parameter exists for the dials or envelope. None was documented.
- **Envelope details.** Whether ENV is RMS or peak, its attack/release, and the output range defaults.
- **Note velocity for pitch mode.** Whether it is fixed, follows level, or is configurable. Not documented.
- **Pitch note gating.** No noise gate or onset threshold parameter was named. "Input Level" may serve that role.
- **Pitch detection internals** and the exact stickiness scale.
- **Key detection.** Detection window length, and whether detection keeps adapting after it locks. Docs say it locks "dynamically", which is ambiguous.
- **Octave shift and bend range limits.** The 1–12 semitone bend range is from a secondary summary only.
- **Chord inversions.** No explicit inversion control was found; only the Block/Cluster/Spread voicings, Follow/Shift and the root bass.
- **Full preset list.** Only Triads, Pop Basic and Pop Advanced were named.
- **Trigger timing behaviour.** Retrigger/cooldown or debounce settings, note length or note-off timing for triggers, and any per-trigger confidence display.
- **Simultaneous triggers.** Whether a trigger and a pitched note can sound from one onset (e.g. a kick sound while singing).
- **MPE.** Not mentioned anywhere; assume not supported.
- **Dubler-side MIDI clock and quantisation.** Only MIDI Capture's post-take cleaning was confirmed.
- **2024–2026 Dubler 2 changelog.** None found; the planned "2.2 separate channels for articulated notes" (forum mention) is unconfirmed.
- **Virtual port name.** The exact port name (e.g. "Dubler 2") shown in DAWs was not confirmed.
- **Pricing.** Varies by source ($99 to $249); irrelevant for spec.

## 4. Reviewer pain points (opportunities for VoxCue)

1. **Pitch needs a skilled, accurate singer.** Reviewers say most generated melodic MIDI needs editing, and "still better for beats than pitch" is a recurring verdict. *Opportunity:* better note segmentation, plus an offline "re-render take" that is cleaner than live output.
2. **Stickiness is a single compromise knob between latency and stability.** It is hard for users to tune. *Opportunity:* separate onset-sensitivity and hold controls, or adaptive hysteresis.
3. **Accuracy drops beyond about 3 triggers.** Similar sounds get confused, and reviewers resorted to overdubbing one drum at a time. *Opportunity:* show a per-trigger confidence/confusion display, and support re-training from mis-hits.
4. **Results depend heavily on mic and setup.** It works best with Vochlea's own mic; with an SM57/58 through an interface, latency is more noticeable and tracking worse. Condensers pick up the room. *Opportunity:* a robust guided calibration (noise floor plus gain) and a visible latency readout.
5. **Fragile MIDI routing across separate processes.** Users hit a virtual MIDI driver that must be enabled, "not showing as MIDI input" issues, Windows 11 MIDI Services breakage, launch-order workarounds, and MIDI Capture failing with "FL Studio ASIO". *Opportunity:* VoxCue as a single in-host FL Studio plugin removes this whole class of problems.
6. **Windows driver hassles.** ASIO4ALL is needed without a native ASIO interface, and generic drivers are unusable.
7. **Limited chord vocabulary.** Custom chord qualities can't be created, there is no explicit inversion control, and chords are unavailable with non-standard custom scales.
8. **Recording a take is blocked while Auto Key Detect is active** in MIDI Capture.
9. **Steep learning curve.** MusicRadar calls it "very sensitive". The two-part workflow (app plus plugin) adds friction.
10. **12-TET only.** There are no microtonal or tuning tables.
