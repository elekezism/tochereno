#pragma once
#include <array>
#include <string>
#include <vector>
#include <cmath>

namespace vox {

// 14 scales (Dubler 2 advertises 14; the exact list is ours).
enum class Scale {
    Chromatic, Major, NaturalMinor, HarmonicMinor, MelodicMinor,
    Dorian, Phrygian, Lydian, Mixolydian, Locrian,
    MajorPentatonic, MinorPentatonic, Blues, WholeTone,
    Count
};

const char* scaleName(Scale s);
// Semitone offsets from the root, ascending, within one octave (e.g. Major = 0 2 4 5 7 9 11).
const std::vector<int>& scaleSteps(Scale s);
// True if MIDI note belongs to scale `s` rooted at pitch class `root` (0 = C).
bool inScale(int midiNote, int root, Scale s);
// Nearest in-scale MIDI note to a fractional MIDI pitch (ties resolved towards `prevNote` if given, else upwards).
int snapToScale(float midiPitch, int root, Scale s, int prevNote = -1);

inline float hzToMidi(float hz) { return 69.0f + 12.0f * std::log2(hz / 440.0f); }
inline float midiToHz(float m)  { return 440.0f * std::exp2((m - 69.0f) / 12.0f); }

} // namespace vox
