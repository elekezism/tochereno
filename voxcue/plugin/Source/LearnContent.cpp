#include "LearnContent.h"

namespace voxcue::learn {

namespace {

// Written for VoxCue only. Keep each guide short enough to read without scrolling much at 900 x 560, and keep
// control names identical to the labels in the editor.
const Guide kGuides[] = {
    {"Getting started in FL Studio",
     "VoxCue is an effect with MIDI output: it goes on the Mixer insert that carries your mic, and its MIDI is "
     "sent to an instrument through FL's MIDI output port.\n\n"
     "1. Mixer (F9): pick a free insert and set its input to your mic (for example Input 1).\n"
     "2. Load VoxCue in the first effect slot of that insert. Sing: the input meter in the header moves.\n"
     "3. Quick check without routing: Settings > Audio output > Preview synth. You now hear VoxCue's own MIDI.\n"
     "4. To play your own sounds: open VoxCue's wrapper settings (gear icon in FL's plugin title bar) and set "
     "MIDI > Output port to a free number, for example 1.\n"
     "5. Open the instrument in the Channel Rack, its wrapper settings, and set MIDI > Input port to the same "
     "number. Set Audio output back to Silent so you don't hear both.\n"
     "6. Header switches: PITCH (sung notes), TRIGGERS (beatbox pads), EXPRESSION (control dials). Channels are "
     "on the Assign tab: notes 1, triggers 10, dial CCs 1 by default.\n\n"
     "Audio settings: use an ASIO driver (or FL Studio ASIO) with a 128-256 sample buffer. The full guide is "
     "docs/fl-studio-setup.md."},

    {"Calibrate your mic",
     "Calibration measures your room and your voice and suggests the input gain and detection thresholds. Use "
     "the mic, distance and interface gain you will perform with.\n\n"
     "1. Click Calibrate in the header (or click the input meter).\n"
     "2. Step 1 (2 s): stay quiet. VoxCue measures the noise floor.\n"
     "3. Step 2 (4 s): sing a few notes, and make a few soft and a few loud mouth sounds (kick, snare, hat). "
     "The soft and loud hits let VoxCue measure your dynamic range.\n"
     "4. The result shows the noise floor, voice level, dynamic range and the suggested values. Apply sets the "
     "input gain, the pitch and trigger gates, the trigger sensitivity and the control-dial level range.\n\n"
     "Re-run it when you change mic, interface gain or room. If it says the input is clipping, turn the "
     "interface gain down; if it says the room is too noisy, move closer to the mic or use a dynamic mic."},

    {"Play melodies",
     "1. Switch PITCH on in the header and open the Play tab.\n"
     "2. Key: pick Key and Scale, or leave Auto-detect key on and sing your melody a couple of times; the key "
     "locks once VoxCue is confident (Key tab: Re-detect, Lock threshold). Key lock snaps every note to the "
     "scale. Click keys on the keyboard to build a Custom scale, or use Sing in notes on the Key tab.\n"
     "3. Voice range: choose the range you sing in (Bass, Baritone, Tenor, Alto, Soprano). A higher range uses a "
     "shorter analysis window, so notes arrive sooner; the delay is shown next to the menu. Full covers every "
     "voice. Instrument is for guitar, bass, violin and other monophonic instruments (wider range, lower "
     "stickiness).\n"
     "4. Stickiness: raise it if notes flicker between neighbours, lower it if notes feel slow to change.\n"
     "5. Octave shift moves everything, for example -1 to sing bass lines.\n"
     "6. Bends (Assign tab): Bend mode Exact follows your voice, Assisted ignores small wobbles near the note "
     "centre but keeps slides. Set Bend range to the instrument's pitch-bend range (often 2 semitones)."},

    {"Chords",
     "Every sung note can play the chord of its scale degree in the current key.\n\n"
     "1. Turn on Chords (Play or Chords tab). Chords need a key that matches a built-in scale; a Custom scale "
     "that matches none can't make chords (the tab says so).\n"
     "2. Pick a Preset (Triads, Sevenths, Pop Basic, Pop Advanced), or set each degree yourself; the preset "
     "then reads Custom. Each label shows the chord it plays, for example ii7 - Dm7.\n"
     "3. Shape it with Voicing (Block, Cluster, Spread), Inversion and Root bass.\n"
     "4. Follow voice off keeps chords in a fixed Octave.\n"
     "5. Chord channel sends chords to their own channel, so a second instrument can play them; Melody note "
     "too also plays the sung note on the note channel."},

    {"Train beatbox triggers",
     "1. Switch TRIGGERS on in the header (you can switch PITCH off while you train) and open the Train tab.\n"
     "2. Click Train on a pad and make that sound until the pass is full (12 examples by default). Vary it a "
     "little, as you would when performing. The pass stops by itself.\n"
     "3. Repeat for each sound you use. Untrained pads never fire.\n"
     "4. Check the feedback: the consistency bar shows how alike the examples are, and 'confused with' warns "
     "when two pads sound too similar. Make the sounds more distinct or add another pass to both.\n"
     "5. Ignore sung notes (on by default) stops sung syllables from firing pads while you sing; the counter "
     "next to it shows how many onsets it ignored. A hard hit still fires. Switch it off for beatbox-only takes "
     "with very fast hits right after held notes.\n"
     "6. Wrong pad fires: raise Min match. Soft hits missed: raise Sensitivity (Settings) or recalibrate. "
     "Double hits: raise Retrigger.\n\n"
     "Each pad's note box sets the MIDI note it sends (Kick 36, Snare 38, ...; FL names MIDI 60 C5)."},

    {"Control dials and FL links",
     "The dials turn your voice into MIDI CC: ENV follows loudness, AAA / EEE / OOO follow the vowel you "
     "sing.\n\n"
     "1. Switch EXPRESSION on in the header. Open the Assign tab.\n"
     "2. Each dial has an On switch, a CC number (defaults 11, 20, 21, 22) and an output range (Out min / "
     "Out max; min above max inverts it).\n"
     "3. To link a dial to an FL knob: right-click the knob in the synth or mixer and choose 'Link to "
     "controller...'. While FL waits, click that dial's MAP button. For one second VoxCue sends only that "
     "dial's CC as a sweep, so FL's auto detect picks the right controller.\n"
     "4. In the link window, check the port is VoxCue's MIDI output port and the channel is the dial channel "
     "(Assign > Control dial CCs).\n"
     "5. Attack, Release, Floor, Ceiling and Smoothing shape how the dials move."},

    {"Capture and drag clips",
     "FL Studio can't record an effect's MIDI output directly, so VoxCue records it for you.\n\n"
     "1. Open the Capture tab. While ARMED (the default) every phrase becomes a take: it starts with the first "
     "note after a pause or when FL starts playing, and ends after Take gap seconds of silence or when FL stops.\n"
     "2. Record chooses what to keep: All, Pitch, Chords or Triggers.\n"
     "3. Clean (default) removes ghost notes and double hits; Raw is exactly what was played. 1/16 quantises; "
     "To key moves the melody from its suggested key to the current key.\n"
     "4. Drag the grip on the left of a take into FL's Playlist, Piano roll or a Channel rack channel. Save "
     "writes a .mid file anywhere.\n\n"
     "Takes are kept for the session only: drag or save the ones you want. Settings > Capture: compensate delay "
     "(on by default) moves notes earlier by the analysis delay so clips line up with the grid."},

    {"Troubleshooting latency",
     "Your total delay is roughly the audio buffer plus VoxCue's analysis window.\n\n"
     "1. Audio buffer: use ASIO (or FL Studio ASIO) at 128-256 samples. Go up one step only if it crackles.\n"
     "2. Voice range (Play tab): pick your own range instead of Full. Soprano answers in about 13 ms, Tenor "
     "about 20 ms, Full about 33 ms (at 48 kHz). Instrument needs the longest window (50 ms) to reach low "
     "bass notes.\n"
     "3. Lower Stickiness or Settings > Onset for faster note starts (at the cost of more flicker).\n"
     "4. Triggers: Window on the Train tab (8-25 ms, default 12). Shorter is faster but needs retraining.\n"
     "5. Report latency to host (Settings) is off by default so FL doesn't delay the whole project. Turn it "
     "on only when you route audio through VoxCue and want FL to line it up; the reported delay follows the "
     "voice range.\n"
     "6. Put VoxCue first on the mic insert and remove heavy plugins from that insert.\n"
     "7. Captured clips are compensated automatically (Capture: compensate delay)."},
};

constexpr int kNumGuides = int(sizeof(kGuides) / sizeof(kGuides[0]));

} // namespace

int numGuides() { return kNumGuides; }

const Guide& guide(int index) { return kGuides[juce::jlimit(0, kNumGuides - 1, index)]; }

juce::String bodyText(int index) { return juce::String::fromUTF8(guide(index).body); }

} // namespace voxcue::learn
