#include "vox/Scales.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdint>

namespace vox {

namespace {

struct ScaleDef { const char* name; std::vector<int> steps; };

const std::array<ScaleDef, size_t(Scale::Count)>& table() {
    static const std::array<ScaleDef, size_t(Scale::Count)> t = {{
        {"Chromatic",        {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11}},
        {"Major",            {0, 2, 4, 5, 7, 9, 11}},
        {"Natural Minor",    {0, 2, 3, 5, 7, 8, 10}},
        {"Harmonic Minor",   {0, 2, 3, 5, 7, 8, 11}},
        {"Melodic Minor",    {0, 2, 3, 5, 7, 9, 11}},
        {"Dorian",           {0, 2, 3, 5, 7, 9, 10}},
        {"Phrygian",         {0, 1, 3, 5, 7, 8, 10}},
        {"Lydian",           {0, 2, 4, 6, 7, 9, 11}},
        {"Mixolydian",       {0, 2, 4, 5, 7, 9, 10}},
        {"Locrian",          {0, 1, 3, 5, 6, 8, 10}},
        {"Major Pentatonic", {0, 2, 4, 7, 9}},
        {"Minor Pentatonic", {0, 3, 5, 7, 10}},
        {"Blues",            {0, 3, 5, 6, 7, 10}},
        {"Whole Tone",       {0, 2, 4, 6, 8, 10}},
        {"Phrygian Dominant",{0, 1, 4, 5, 7, 8, 10}},
        {"Custom",           {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11}},
    }};
    return t;
}

// Bitmask of pitch classes (relative to root) for fast membership tests.
const std::array<unsigned, size_t(Scale::Count)>& masks() {
    static const std::array<unsigned, size_t(Scale::Count)> m = [] {
        std::array<unsigned, size_t(Scale::Count)> r{};
        for (size_t i = 0; i < r.size(); ++i)
            for (int s : table()[i].steps) r[i] |= 1u << s;
        return r;
    }();
    return m;
}

inline size_t idx(Scale s) {
    const int i = int(s);
    return (i >= 0 && i < int(Scale::Count)) ? size_t(i) : 0;   // out-of-range -> Chromatic
}

inline int pc(int n) { return ((n % 12) + 12) % 12; }

inline uint16_t rotateMask(unsigned relMask, int root) {
    const int r = pc(root);
    const unsigned m = relMask & 0xFFFu;
    return uint16_t(((m << r) | (m >> (12 - r))) & 0xFFFu);
}

} // namespace

uint16_t scaleMask(Scale s, int root) { return rotateMask(masks()[idx(s)], root); }

uint16_t effectiveMask(Scale s, int root, uint16_t customMask) {
    if (s == Scale::Custom) return (customMask & kChromaticMask) ? uint16_t(customMask & kChromaticMask) : kChromaticMask;
    return scaleMask(s, root);
}

int maskSize(uint16_t mask) {
    int n = 0;
    for (int k = 0; k < 12; ++k) n += (mask >> k) & 1;
    return n;
}

int maskDistance(uint16_t a, uint16_t b) { return maskSize(uint16_t((a ^ b) & kChromaticMask)); }

bool inScale(int midiNote, uint16_t mask) {
    mask &= kChromaticMask;
    if (!mask) return true;
    return (mask >> pc(midiNote)) & 1u;
}

int snapToScale(float midiPitch, uint16_t mask, int prevNote) {
    if (!std::isfinite(midiPitch)) return prevNote >= 0 ? prevNote : 60;
    mask &= kChromaticMask;
    if (!mask) mask = kChromaticMask;
    const int centre = int(std::lround(midiPitch));
    int best = -1;
    float bestDist = 1e9f;
    // +-6 semitones covers every pitch class, so any non-empty mask has a candidate.
    for (int c = centre - 6; c <= centre + 6; ++c) {
        if (c < 0 || c > 127 || !((mask >> pc(c)) & 1u)) continue;
        const float dist = std::fabs(midiPitch - float(c));
        if (dist < bestDist - 1e-4f) { best = c; bestDist = dist; }
        else if (std::fabs(dist - bestDist) <= 1e-4f) {
            // Tie: towards prevNote if given, else upwards.
            if (prevNote >= 0) { if (std::abs(c - prevNote) < std::abs(best - prevNote)) best = c; }
            else if (c > best) best = c;
        }
    }
    if (best < 0) best = std::clamp(centre, 0, 127);
    return best;
}

int closestScale(uint16_t mask, int& root, int preferredRoot, int* distance) {
    mask &= kChromaticMask;
    root = 0;
    if (!mask) { if (distance) *distance = 0; return int(Scale::Chromatic); }
    int best = int(Scale::Chromatic), bestD = 1 << 20;
    bool best7 = false, bestPref = false;
    for (int s = 0; s < kNumBuiltinScales; ++s) {
        const bool is7 = table()[size_t(s)].steps.size() == 7;
        for (int r = 0; r < 12; ++r) {
            if (s == int(Scale::Chromatic) && r > 0) break;   // all rotations identical
            const int d = maskDistance(mask, scaleMask(Scale(s), r));
            const bool pref = preferredRoot >= 0 && r == pc(preferredRoot);
            bool better = false;
            if (d != bestD) better = d < bestD;
            else if (is7 != best7) better = is7;
            else if (pref != bestPref) better = pref;
            if (better) { best = s; root = r; bestD = d; best7 = is7; bestPref = pref; }
        }
    }
    if (distance) *distance = bestD;
    return best;
}

bool matchBuiltinScale(uint16_t mask, int preferredRoot, Scale& scale, int& root) {
    mask &= kChromaticMask;
    if (!mask) mask = kChromaticMask;
    int d = 0;
    const int s = closestScale(mask, root, preferredRoot, &d);
    if (d != 0) return false;
    scale = Scale(s);
    return true;
}

bool chordsAvailable(Scale s, uint16_t customMask) {
    if (s != Scale::Custom) return true;
    Scale sc; int r;
    return matchBuiltinScale(customMask, -1, sc, r);
}

const char* scaleName(Scale s) { return table()[idx(s)].name; }

const std::vector<int>& scaleSteps(Scale s) { return table()[idx(s)].steps; }

bool inScale(int midiNote, int root, Scale s) {
    return (masks()[idx(s)] >> pc(midiNote - root)) & 1u;
}

int snapToScale(float midiPitch, int root, Scale s, int prevNote) {
    return snapToScale(midiPitch, scaleMask(s, root), prevNote);
}

} // namespace vox
