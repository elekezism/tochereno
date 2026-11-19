#include "vox/Chords.h"
#include <algorithm>

namespace vox {

namespace detail {
// Non-allocating core of chordFor(): writes up to maxOut ascending, unique notes, returns the count.
int chordNotes(int note, int root, Scale scale, const ChordSettings& cs, int* out, int maxOut);
}

namespace {

inline int pc(int n) { return ((n % 12) + 12) % 12; }

// Diatonic degree (0..6) of a semitone interval above the key root, for non-heptatonic scales.
constexpr int kDegreeOfInterval[12] = {0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6};

int qualityIntervals(ChordQuality q, int* iv) {
    switch (q) {
        case ChordQuality::Minor: iv[0] = 0; iv[1] = 3; iv[2] = 7; return 3;
        case ChordQuality::Dim:   iv[0] = 0; iv[1] = 3; iv[2] = 6; return 3;
        case ChordQuality::Aug:   iv[0] = 0; iv[1] = 4; iv[2] = 8; return 3;
        case ChordQuality::Sus2:  iv[0] = 0; iv[1] = 2; iv[2] = 7; return 3;
        case ChordQuality::Sus4:  iv[0] = 0; iv[1] = 5; iv[2] = 7; return 3;
        case ChordQuality::Maj7:  iv[0] = 0; iv[1] = 4; iv[2] = 7; iv[3] = 11; return 4;
        case ChordQuality::Min7:  iv[0] = 0; iv[1] = 3; iv[2] = 7; iv[3] = 10; return 4;
        case ChordQuality::Dom7:  iv[0] = 0; iv[1] = 4; iv[2] = 7; iv[3] = 10; return 4;
        case ChordQuality::Power: iv[0] = 0; iv[1] = 7; iv[2] = 12; return 3;
        case ChordQuality::Major:
        default:                  iv[0] = 0; iv[1] = 4; iv[2] = 7; return 3;
    }
}

} // namespace

int detail::chordNotes(int note, int root, Scale scale, const ChordSettings& cs, int* out, int maxOut) {
    if (maxOut <= 0) return 0;
    note = std::clamp(note, 0, 127);
    const std::vector<int>& steps = scaleSteps(scale);
    const int rel = pc(note - root);

    // Scale degree of the sung note (index into cs.degree).
    int stepIdx = -1;
    for (size_t i = 0; i < steps.size(); ++i) if (steps[i] == rel) { stepIdx = int(i); break; }
    const bool heptatonic = steps.size() == 7;
    const int degree = (heptatonic && stepIdx >= 0) ? stepIdx : kDegreeOfInterval[rel];

    ChordQuality q = cs.degree[std::clamp(degree, 0, 6)];
    int iv[8];
    int n = 0;
    if (q == ChordQuality::Auto || q >= ChordQuality::Count) {
        if (heptatonic && stepIdx >= 0) {
            // Stack scale thirds: degrees d, d+2, d+4.
            iv[0] = 0;
            for (int k = 1; k <= 2; ++k) {
                const int j = stepIdx + 2 * k;
                iv[k] = steps[size_t(j % 7)] + 12 * (j / 7) - steps[size_t(stepIdx)];
            }
            n = 3;
        } else {
            // Non-heptatonic / chromatic / out-of-scale: major triad, or minor when the scale has
            // a minor but no major third above the sung note (e.g. minor pentatonic, blues).
            const bool maj3 = inScale(note + 4, root, scale);
            const bool min3 = inScale(note + 3, root, scale);
            n = qualityIntervals((!maj3 && min3) ? ChordQuality::Minor : ChordQuality::Major, iv);
        }
    } else {
        n = qualityIntervals(q, iv);
    }

    // Voicing on root-position intervals. Index 1 = "third", 2 = "fifth", 3 = "seventh".
    switch (cs.voicing) {
        case Voicing::Open:     // open position: third up an octave (C E G -> C G E')
            if (n >= 3) { iv[1] += 12; if (n >= 4) iv[3] += 12; }
            break;
        case Voicing::Spread:   // root, fifth + 1 oct, third + 2 oct (C G' E'')
            if (n >= 3) { iv[2] += 12; iv[1] += 24; if (n >= 4) iv[3] += 24; }
            break;
        default: break;
    }
    std::sort(iv, iv + n);

    // Inversion k: the bass becomes the k-th chord tone. Done by dropping the top (n - k) notes an
    // octave (rather than raising the bottom ones) so the sung note itself stays in the chord.
    const int inv = std::clamp(cs.inversion, 0, 3) % n;
    const int drops = inv > 0 ? n - inv : 0;
    for (int k = 0; k < drops; ++k) { iv[n - 1] -= 12; std::sort(iv, iv + n); }

    if (cs.includeRootBass) {
        int bass = iv[0] - 12;
        bass -= ((bass % 12) + 12) % 12;          // root pitch class, below the lowest note
        iv[n++] = bass;
    }

    // Absolute notes, folded into 0..127 by octaves, deduplicated, ascending.
    int count = 0;
    for (int k = 0; k < n && count < maxOut; ++k) {
        int v = note + iv[k];
        while (v < 0) v += 12;
        while (v > 127) v -= 12;
        bool dup = false;
        for (int j = 0; j < count; ++j) if (out[j] == v) { dup = true; break; }
        if (!dup) out[count++] = v;
    }
    std::sort(out, out + count);
    return count;
}

std::vector<int> chordFor(int note, int root, Scale scale, const ChordSettings& cs) {
    int buf[8];
    const int n = detail::chordNotes(note, root, scale, cs, buf, 8);
    return std::vector<int>(buf, buf + n);
}

const char* chordQualityName(ChordQuality q) {
    switch (q) {
        case ChordQuality::Auto:  return "Auto";
        case ChordQuality::Major: return "Major";
        case ChordQuality::Minor: return "Minor";
        case ChordQuality::Dim:   return "Dim";
        case ChordQuality::Aug:   return "Aug";
        case ChordQuality::Sus2:  return "Sus2";
        case ChordQuality::Sus4:  return "Sus4";
        case ChordQuality::Maj7:  return "Maj7";
        case ChordQuality::Min7:  return "Min7";
        case ChordQuality::Dom7:  return "Dom7";
        case ChordQuality::Power: return "Power";
        default:                  return "?";
    }
}

} // namespace vox
