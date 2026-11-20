#pragma once
#include <vector>
#include "Scales.h"

namespace vox {

// Chord qualities. Order is stable (stored in presets/parameters): new ones are appended before Count.
// Auto  = diatonic triad of the current scale (stacked scale thirds).
// Auto7 = diatonic seventh chord of the current scale (stacked scale thirds, 4 notes).
enum class ChordQuality {
    Auto, Major, Minor, Dim, Aug, Sus2, Sus4, Maj7, Min7, Dom7, Power,
    Auto7, Add9, MinAdd9, Maj9, Min9, HalfDim7,
    Count
};

// Voicings (names follow Dubler 2):
//  Block   - close position: chord tones stacked within about an octave above the chord root.
//  Cluster - chord tones (plus the diatonic 2nd/9th) packed into the narrowest span around the
//            chord root, which stays in place. Inversion is ignored for Cluster.
//  Spread  - chord tones distributed over four octave ranges above the chord root
//            (root | fifth +1 oct | third +2 oct | 7th/9th or root +3 oct); with the root bass the
//            chord covers five octave ranges.
enum class Voicing { Block, Cluster, Spread, Count, Close = Block };

// Chord mapping palettes (F28). Triads/Sevenths work for every scale; PopBasic/PopAdvanced have
// hand-picked palettes for Major and Natural Minor and fall back to diatonic triads/sevenths for
// other scales. Custom = leave the per-degree table as the user set it.
enum class ChordPreset { Triads, Sevenths, PopBasic, PopAdvanced, Custom, Count };

struct ChordSettings {
    // Per scale degree (index 0..6) quality; Auto = diatonic triad of the current scale.
    ChordQuality degree[7] = {ChordQuality::Auto, ChordQuality::Auto, ChordQuality::Auto, ChordQuality::Auto,
                              ChordQuality::Auto, ChordQuality::Auto, ChordQuality::Auto};
    Voicing voicing = Voicing::Block;
    int inversion = 0;            // 0..3 (Block and Spread)
    bool includeRootBass = false; // add the chord root one octave below the lowest chord note (F32)
    // Output routing (F33). channel 0 = same channel as the melody. When the chord channel differs
    // from the melody channel and playMelodyNote is true, the sung note also sounds on the melody
    // channel. On a shared channel only the chord is played (it contains the sung note when follow is on).
    int channel = 0;
    bool playMelodyNote = true;
    // Follow / Shift (F31). follow = the chord root is the sung (octave-shifted) note. follow off =
    // the chord root is the sung pitch class placed in MIDI octave `octave`, using the C4 = 60
    // convention (chord root = 12 * (octave + 1) + pitch class, so octave 4 -> C4 = 60 .. B4 = 71).
    bool follow = true;
    int octave = 4;               // -1..9, used when follow == false
};

// Returns MIDI notes of the chord for sung `note` in key (root, scale). With follow on it always
// contains `note` (except with Cluster + inversion, which is ignored anyway). Ascending, unique.
// Scale::Custom is treated as Chromatic here; NoteTracker resolves custom masks first.
std::vector<int> chordFor(int note, int root, Scale scale, const ChordSettings& cs);
const char* chordQualityName(ChordQuality q);
const char* voicingName(Voicing v);
const char* chordPresetName(ChordPreset p);
// Fills out[7] with the per-degree qualities of preset `p` for `scale`. Custom leaves `out` unchanged.
void chordPresetDegrees(ChordPreset p, Scale scale, ChordQuality out[7]);
inline void applyChordPreset(ChordSettings& cs, ChordPreset p, Scale scale) { chordPresetDegrees(p, scale, cs.degree); }

} // namespace vox
