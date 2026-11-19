#include "vox/Scales.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>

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

} // namespace

const char* scaleName(Scale s) { return table()[idx(s)].name; }

const std::vector<int>& scaleSteps(Scale s) { return table()[idx(s)].steps; }

bool inScale(int midiNote, int root, Scale s) {
    return (masks()[idx(s)] >> pc(midiNote - root)) & 1u;
}

int snapToScale(float midiPitch, int root, Scale s, int prevNote) {
    if (!std::isfinite(midiPitch)) return prevNote >= 0 ? prevNote : 60;
    const int centre = int(std::lround(midiPitch));
    int best = -1;
    float bestDist = 1e9f;
    // Every scale here has gaps of at most 3 semitones, so +-6 always contains a candidate.
    for (int c = centre - 6; c <= centre + 6; ++c) {
        if (c < 0 || c > 127 || !inScale(c, root, s)) continue;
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

} // namespace vox
