#pragma once
#include <vector>
#include "Scales.h"

namespace vox {

enum class ChordQuality { Auto, Major, Minor, Dim, Aug, Sus2, Sus4, Maj7, Min7, Dom7, Power, Count };
enum class Voicing { Close, Open, Spread, Count };

struct ChordSettings {
    // Per scale degree (index 0..6) quality; Auto = diatonic triad of the current scale.
    ChordQuality degree[7] = {ChordQuality::Auto, ChordQuality::Auto, ChordQuality::Auto, ChordQuality::Auto,
                              ChordQuality::Auto, ChordQuality::Auto, ChordQuality::Auto};
    Voicing voicing = Voicing::Close;
    int inversion = 0;            // 0..3
    bool includeRootBass = false; // add root one octave down
};

// Returns MIDI notes of the chord for sung `note` in key (root, scale). Always contains at least `note`.
std::vector<int> chordFor(int note, int root, Scale scale, const ChordSettings& cs);
const char* chordQualityName(ChordQuality q);

} // namespace vox
