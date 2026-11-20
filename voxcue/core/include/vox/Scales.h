#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>
#include <cmath>

namespace vox {

// 15 built-in scales (reviews of Dubler 2 count 15; the exact list is ours) plus `Custom`.
// `Custom` is not a scale by itself: it means "use NoteSettings::customMask" (a 12-bit set of
// absolute pitch classes). Without a mask, Custom behaves like Chromatic.
enum class Scale {
    Chromatic, Major, NaturalMinor, HarmonicMinor, MelodicMinor,
    Dorian, Phrygian, Lydian, Mixolydian, Locrian,
    MajorPentatonic, MinorPentatonic, Blues, WholeTone,
    PhrygianDominant,
    Custom,
    Count
};
constexpr int kNumBuiltinScales = int(Scale::Custom);   // 15

// Pitch-class masks: bit k set = pitch class k (0 = C ... 11 = B) is allowed. Absolute, not root-relative.
constexpr uint16_t kChromaticMask = 0x0FFF;

const char* scaleName(Scale s);
// Semitone offsets from the root, ascending, within one octave (e.g. Major = 0 2 4 5 7 9 11).
// Custom -> chromatic steps.
const std::vector<int>& scaleSteps(Scale s);
// Absolute pitch-class mask of built-in scale `s` rooted at `root` (Custom -> kChromaticMask).
uint16_t scaleMask(Scale s, int root);
// Mask actually used for (scale, root, customMask): Custom -> customMask (empty -> chromatic).
uint16_t effectiveMask(Scale s, int root, uint16_t customMask);
int maskSize(uint16_t mask);                       // number of pitch classes in the mask
int maskDistance(uint16_t a, uint16_t b);          // number of differing pitch classes

// True if MIDI note belongs to scale `s` rooted at pitch class `root` (0 = C).
bool inScale(int midiNote, int root, Scale s);
bool inScale(int midiNote, uint16_t mask);         // empty mask = chromatic
// Nearest in-scale MIDI note to a fractional MIDI pitch (ties resolved towards `prevNote` if given, else upwards).
int snapToScale(float midiPitch, int root, Scale s, int prevNote = -1);
int snapToScale(float midiPitch, uint16_t mask, int prevNote = -1);   // empty mask = chromatic

// Best matching built-in scale (as int(Scale)) for a pitch-class mask; `root` receives its root.
// Ranking: fewest differing pitch classes, then 7-note scales, then `preferredRoot` (if >= 0),
// then built-in order (Major before its modes). Empty mask -> Chromatic, root 0.
// `distance` (optional) receives the number of differing pitch classes (0 = exact match).
int closestScale(uint16_t mask, int& root, int preferredRoot = -1, int* distance = nullptr);
// Exact match of a custom mask to a built-in scale (needed for chords, F29). Returns false if none.
bool matchBuiltinScale(uint16_t mask, int preferredRoot, Scale& scale, int& root);
// True if chords can be generated for (scale, customMask): any built-in scale, or a custom mask
// that exactly matches a built-in scale.
bool chordsAvailable(Scale s, uint16_t customMask);

inline float hzToMidi(float hz) { return 69.0f + 12.0f * std::log2(hz / 440.0f); }
inline float midiToHz(float m)  { return 440.0f * std::exp2((m - 69.0f) / 12.0f); }

} // namespace vox
