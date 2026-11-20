# Using VoxCue in FL Studio (21, 2024, 2025)

VoxCue listens to a microphone and turns your voice into MIDI: sung pitch into notes, bends and
chords; beatbox sounds into drum triggers; loudness and vowels into MIDI CC. This guide covers
installing the VST3, routing the mic, sending VoxCue's MIDI to an instrument, and recording it.

**Quick start without any routing:** load VoxCue on the mic's Mixer insert, set *Settings → Audio
output* to **Preview synth**, and sing. To get the MIDI into your project, open the **Capture** tab and
drag the take into the Playlist or Piano roll (section 7). Routing to a real instrument (sections 5–6)
is only needed for live playing through your own sounds.

The plugin window has six tabs: **Play** (note display, key, keyboard, pads and dials), **Train**
(beatbox triggers), **Chords**, **Assign** (MIDI channels, pitch bend, expression CCs), **Capture**
(recorded takes) and **Settings** (audio output, latency, detection). The header holds the
PITCH / TRIGGERS / EXPRESSION switches, the **profile** selector, the input meter and **Panic**.

## Why VoxCue is an effect, not an instrument

VoxCue needs **audio in** (your mic) and sends **MIDI out**. In FL Studio:

- **Instruments (generators)** sit in the Channel Rack. A VST3 instrument there can't easily take a
  live mic signal.
- **Effects** sit in Mixer inserts, and a Mixer insert is where an audio-interface input arrives.
  FL's plugin wrapper lets any effect send its MIDI to a numbered **MIDI output port**.

So VoxCue is built as a VST3 **effect** (category `Fx`) with a MIDI output (`IS_SYNTH FALSE`,
`NEEDS_MIDI_OUTPUT TRUE`). It shows up under *Effects* in FL's plugin database. The same build
also works as an insert effect in hosts like Reaper, Bitwig, Cubase and Ableton Live 11+. VoxCue
is silent by default. *Settings → Audio output* offers **Monitor input** (hear the mic through it) and
**Preview synth** (hear VoxCue's own MIDI, see below).

## 1. Install the VST3

1. Get `VoxCue.vst3`, either from the `VoxCue-VST3-Windows` CI artifact or from your own build
   (`build/plugin/VoxCue_artefacts/Release/VST3/VoxCue.vst3`).
2. Copy the **whole `VoxCue.vst3` folder** to `C:\Program Files\Common Files\VST3\`.
   (On macOS, copy it to `/Library/Audio/Plug-Ins/VST3/` or `~/Library/Audio/Plug-Ins/VST3/`.)
3. Unofficial builds aren't code-signed. Windows SmartScreen and macOS Gatekeeper may warn you.
   Allow the plugin only if you trust where the build came from.

## 2. Refresh FL Studio's plugin database

1. Open **Options → Manage plugins** (the *Plugin Manager*).
2. Check that `C:\Program Files\Common Files\VST3` is in the search paths (it is by default).
3. Click **Find installed plugins** (you can turn on *Verify plugins*). VoxCue should appear in
   the list under the *Effect* type.
4. Optional: click the star next to VoxCue to add it to the effects browser/favourites.

## 3. Set up audio for low latency

1. Open **Options → Audio settings**.
2. Device: pick your interface's **ASIO** driver. If it has none, use **FL Studio ASIO**. Avoid
   "Primary sound driver".
3. Buffer length: **128–256 samples** (about 3–6 ms at 44.1/48 kHz). If you hear crackles, go up
   one step.
4. Sample rate 44.1 kHz or 48 kHz both work.
5. VoxCue needs a short analysis window (about 33 ms; shown in *Settings*). By default it does
   **not** report that delay to FL Studio: reporting it would make FL delay-compensate the whole
   project, which makes live playing feel worse, and VoxCue already sends each MIDI event as early
   as it can. Turn on *Settings → Report latency to host* only if you route audio through VoxCue
   and want FL to line it up. While you perform live, your total delay is roughly buffer + analysis
   window.

## 4. Route the microphone into a Mixer insert

1. Open the Mixer (**F9**) and select a free insert, for example *Insert 1*.
2. In the insert's input selector (top right of the Mixer, the *(none)* drop-down), choose your mic
   input, for example *Input 1* (mono) or *In 1 - In 2* (stereo).
3. In the same insert, open an empty effect slot and choose **VoxCue**. Put it first, so it gets
   the raw mic before any reverb or compression.
4. Sing. The **input meter** in VoxCue's header should move. If it barely moves, raise the
   interface gain or VoxCue's *Input gain*. Aim for peaks around -12 dBFS.
5. To hear the instrument but not the mic, leave VoxCue's audio output **Silent** (the default).
   With monitoring off, you don't need to arm the insert for recording.

## Preview synth (no routing needed)

Set *Settings → Audio output* to **Preview synth** to hear VoxCue's MIDI straight from the mic insert:
a soft 8-voice saw/triangle synth on the note channel (it follows pitch bend, using VoxCue's bend
range), and small synthesised drums on the trigger channel (36 kick, 38 snare, 42 closed hat,
46 open hat, 39 clap, other notes a click). *Preview synth level* sets its volume. Use it to audition
and train. Switch it back to **Silent** once a real instrument plays the MIDI, or you'll hear both.

## 5. Turn on VoxCue's MIDI output port

1. In the VoxCue window, click the **gear / settings icon** in FL's wrapper title bar (top-left
   *Plugin options* arrow, then **Settings** on older layouts). This opens the wrapper's
   *VST wrapper settings* page.
2. Under **MIDI**, set **Output port** to a free number, for example **1**. This is the number the
   instrument listens to. (*Input port* can stay at "-": VoxCue ignores incoming MIDI.)
3. Check that *Send note release* (if shown) is enabled.

## 6. Point an instrument at that port

1. Add an instrument to the Channel Rack, for example a VST piano or bass synth, or FLEX.
2. Open the instrument and, from its wrapper's gear/settings icon, set **MIDI → Input port** to the
   **same number** (1).
   - For instruments with no *Input port* setting in the wrapper, open the channel's
     **Channel settings → Miscellaneous functions** (wrench tab) and look for the MIDI input port.
     Where that isn't offered, use a VST instrument.
3. Sing a note. The instrument should play. Each VoxCue section uses its own MIDI channel, set in
   *Assign → MIDI channels*:
   - **Pitch notes** on channel 1 (default)
   - **Beatbox triggers** on channel 10 (default, GM drums)
   - **Expression CCs** on channel 1 (default)

   For drums, point a second instrument (for example FPC or a drum sampler) at the same port. If
   the instruments should ignore each other's channels, filter by channel in their settings. You
   can also give each section its own channel and instrument.
4. **Pitch bend:** if *Pitch bend* is set to Exact or Assisted, set VoxCue's *Bend range* to the
   instrument's pitch-bend range. Most synths default to ±2 semitones.

## 7. Record the performance

### Recommended: the Capture tab (drag and drop)

FL Studio can't record an effect plugin's MIDI output directly, so VoxCue records it for you. While
**ARMED** (the default; it stays armed between takes), every phrase you perform becomes a **take**
in the *Capture* tab's clip history (the last 20 are kept, newest at the top):

- A take starts with the first note after a pause, or when you press Play in FL. It ends after
  *Take gap* seconds of silence (default 2 s) or when you stop FL.
- *Record* chooses what to keep: **All**, **Pitch**, **Chords** or **Triggers** (filtered by the
  channels on the *Assign* tab). Chords currently share the note channel, so *Pitch* and *Chords*
  capture the same channel.
- Each take shows its time, length, note count and a **suggested key** (from a duration-weighted
  pitch histogram compared with major/minor key profiles).
- **Clean / Raw**: *Clean* (default) removes ghost notes shorter than *Clean: min note* (default
  40 ms), joins same-pitch fragments less than 20 ms apart, removes short passing notes sung while
  sliding between two longer notes, and drops double trigger hits. *Raw* is exactly what was played.
- **1/16** quantises the take to sixteenth notes at the take's tempo (FL's tempo if FL was playing,
  otherwise 120 bpm).
- **To key** transposes the melody from the suggested key to the key selected on the *Play* tab
  (root shift only; drums are never transposed).
- **Drag the grip** (the ☰ handle on the left) into FL Studio: onto the **Playlist** (creates a
  pattern), into the **Piano roll**, or onto a Channel rack channel. The clip is a standard type-1
  `.mid` (960 PPQ, with tempo) written to your temp folder. If FL asks to import the tempo, you can
  decline. Takes recorded while FL was playing start on the bar line before the first note, so a
  clip dropped on a bar keeps its timing.
- **Save** writes the `.mid` anywhere; **X** deletes the take; *Clear all* empties the history.

Takes live in memory for the session. They are not saved with the project, so drag or save the
ones you want to keep.

### Alternative: record live MIDI into the Piano roll (loopMIDI)

Use this when you want FL's own recording (for example to record automation at the same time).

1. Install a loopback MIDI driver. On Windows, use **loopMIDI** (free, by Tobias Erichsen); create
   one port called *VoxCue Loop*. On macOS, use the **IAC Driver** in *Audio MIDI Setup*.
2. In **Options → MIDI settings**:
   - Under **Output**, select *VoxCue Loop* and give it a **Port** number, for example **5**.
   - Under **Input**, enable *VoxCue Loop*. Leave *Controller type* on "(generic controller)".
3. Set VoxCue's wrapper **MIDI output port** to that same number (5). VoxCue's MIDI now leaves FL
   through loopMIDI and comes straight back in as if it were a hardware keyboard.
4. Select the target instrument in the Channel Rack (FL sends controller input to the selected
   channel). Arm recording with **Record (R)**, choose *Notes and automation*, and press Play.
   Sing, and the notes appear in that channel's **Piano roll**.
5. Tip: if MIDI goes through loopMIDI this way, don't also send the instrument VoxCue's port
   directly, or every note will play twice.

**Alternative:** run the **VoxCue Standalone** app (`VoxCue.exe`). In its *Options → Audio/MIDI
Settings*, pick your mic as input and *VoxCue Loop* (loopMIDI) as **MIDI output**. Then enable
*VoxCue Loop* as an input in FL. FL treats VoxCue like any USB MIDI keyboard, and the FL project
stays free of the effect. (The standalone app has the Capture tab too.)

If you only need the sound, not editable notes, you can also record or render the instrument's
Mixer insert as audio.

After recording, use **Piano roll → Tools → Quantize** (Ctrl+Q) to tighten timing if you need to.

## 8. Train the beatbox triggers

1. Click **TRIGGERS** in VoxCue's header to enable trigger mode. You can switch off **PITCH**
   while you train.
2. Open the **Train** tab. There are 8 pads: Kick, Snare, Hat, Open Hat, Tom, Clap, Rim and Perc.
   Double-click a name to rename it, and use the note box to choose the MIDI note it sends. The
   defaults are GM drum notes: Kick C3 (36), Snare D3 (38), and so on. FL names MIDI 60 as C5.
3. Click **Train** on a pad. It turns orange and the button reads *Stop (n)*. Make that sound
   **5–10 times** with short pauses, varying it a little as you would when performing. The counter
   goes up once per detected hit.
4. Click **Stop** and repeat for the other pads. Train only the sounds you use. Untrained pads
   never fire.
5. Beatbox your pattern. Each pad **flashes** when it fires and shows the match confidence.
   - If wrong pads fire, add more examples to both pads, or raise **Min match** so that unclear
     sounds fire nothing.
   - If quiet hits are missed, raise **Sensitivity** or lower the trigger **Gate** (*Settings*).
   - If a pad double-fires, raise **Retrigger** (the minimum interval).
   - **Clear** forgets a pad's examples.
6. Training data is saved with the FL project, with FL presets (the plugin state) and in VoxCue
   **profiles**. Re-train if you change microphone or room.

## Profiles

A profile stores everything: key and scale, chords, trained triggers and their names, MIDI channels
and CCs, detection settings and capture settings. Use one per song, live set, microphone or singer.
The header's profile menu lists them; choosing one loads it.

- **Save** writes the current settings into the selected profile (or asks for a name).
- **...** → *Save as*, *Duplicate* (keeps the original untouched and switches to the copy),
  *Rename*, *Delete*, *Show profiles folder*, *Restore factory profiles*.
- Three factory profiles are created on first run: **Beatbox Kit** (triggers on, pitch off; pads on
  notes 36/38/42/46, untrained), **Melody – Major Key** (C major, key lock) and **Bass – Octave Down**
  (A minor, one octave down).
- Files live in `%APPDATA%\VoxCue\Profiles` (Windows), `~/Library/VoxCue/Profiles` (macOS) or
  `~/.config/VoxCue/Profiles` (Linux) as `.voxprofile` XML files, so you can copy them between
  computers.

## 9. Pitch and expression tips

- **Key / Scale + Key lock** (Play tab) snap your singing to the scale. The keyboard highlights the
  in-scale keys, marks the root and lights the note being sent. **Auto-detect
  key** listens to a phrase and sets major/minor by itself. The detected key appears under the
  note display.
- **Chords:** turn on *Chords* (Play or Chords tab) to play a chord on every sung note. Each scale degree (I–VII) can
  use *Auto* (the diatonic triad) or a fixed quality. *Voicing*, *Inversion* and *Add root bass*
  shape the chord.
- **Octave** moves everything up or down. Use it to sing bass lines in a comfortable range.
- If notes **flicker** between neighbours, raise *Hysteresis* or *Min note*. If notes **drop out**,
  lower *Gate* and *Confidence* in *Settings*. (*Stickiness* is the hysteresis control.)
- **Expression:** enable **EXPRESSION**, then (on the *Assign* tab) map the *Level* CC (default CC 11) and the vowel CCs
  (A/E/O = CC 20/21/22) in your synth or with FL's **Link to controller**. Turn on *Omni* or
  choose VoxCue's expression channel and port.
- **Panic** (header) sends All Notes Off on every VoxCue channel if a note gets stuck.
  Bypassing or removing VoxCue does the same.

## Troubleshooting

| Symptom | Fix |
|---|---|
| VoxCue doesn't appear | Re-run *Find installed plugins*. Check that the folder `VoxCue.vst3` (not just a `.dll`) is in `Common Files\VST3` and that you use 64-bit FL Studio. |
| The meter moves but nothing plays | The output port numbers don't match, the instrument isn't listening on that port, or PITCH/TRIGGERS are off in VoxCue's header. |
| Notes play twice | The instrument gets VoxCue both through the port and through loopMIDI. Use only one route. |
| Everything feels late | Use ASIO with a buffer of 128–256 samples, and switch off other plugins on the mic insert. |
| Stuck note | Click **Panic** in VoxCue's header. |
| Hear a synth and your instrument at once | *Settings → Audio output* is on **Preview synth**; set it to **Silent**. |
| The whole project feels delayed | Turn off *Settings → Report latency to host*. |
| No takes appear in Capture | Check **ARMED**, the *Record* filter, and the MIDI channels on *Assign*. |
