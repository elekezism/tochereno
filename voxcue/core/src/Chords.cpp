#include "vox/Chords.h"
#include <algorithm>
#include <initializer_list>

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
        case ChordQuality::Minor:    iv[0] = 0; iv[1] = 3; iv[2] = 7; return 3;
        case ChordQuality::Dim:      iv[0] = 0; iv[1] = 3; iv[2] = 6; return 3;
        case ChordQuality::Aug:      iv[0] = 0; iv[1] = 4; iv[2] = 8; return 3;
        case ChordQuality::Sus2:     iv[0] = 0; iv[1] = 2; iv[2] = 7; return 3;
        case ChordQuality::Sus4:     iv[0] = 0; iv[1] = 5; iv[2] = 7; return 3;
        case ChordQuality::Maj7:     iv[0] = 0; iv[1] = 4; iv[2] = 7; iv[3] = 11; return 4;
        case ChordQuality::Min7:     iv[0] = 0; iv[1] = 3; iv[2] = 7; iv[3] = 10; return 4;
        case ChordQuality::Dom7:     iv[0] = 0; iv[1] = 4; iv[2] = 7; iv[3] = 10; return 4;
        case ChordQuality::Power:    iv[0] = 0; iv[1] = 7; iv[2] = 12; return 3;
        case ChordQuality::Add9:     iv[0] = 0; iv[1] = 4; iv[2] = 7; iv[3] = 14; return 4;
        case ChordQuality::MinAdd9:  iv[0] = 0; iv[1] = 3; iv[2] = 7; iv[3] = 14; return 4;
        case ChordQuality::Maj9:     iv[0] = 0; iv[1] = 4; iv[2] = 7; iv[3] = 11; iv[4] = 14; return 5;
        case ChordQuality::Min9:     iv[0] = 0; iv[1] = 3; iv[2] = 7; iv[3] = 10; iv[4] = 14; return 5;
        case ChordQuality::HalfDim7: iv[0] = 0; iv[1] = 3; iv[2] = 6; iv[3] = 10; return 4;
        case ChordQuality::Major:
        default:                     iv[0] = 0; iv[1] = 4; iv[2] = 7; return 3;
    }
}

// Unique pitch classes (0..11, relative to the chord root) of `n` intervals, ascending.
int pitchClasses(const int* iv, int n, int* pcs) {
    bool has[12] = {};
    for (int k = 0; k < n; ++k) has[pc(iv[k])] = true;
    int m = 0;
    for (int k = 0; k < 12; ++k) if (has[k]) pcs[m++] = k;
    return m;
}

// Cluster: all chord pitch classes (+ the 2nd/9th) in the narrowest span, chord root kept at 0.
int clusterVoicing(int* iv, int n, int second) {
    int pcs[13];
    int tmp[13];
    for (int k = 0; k < n; ++k) tmp[k] = iv[k];
    tmp[n] = second;
    const int m = pitchClasses(tmp, n + 1, pcs);
    // Omit the largest cyclic gap: the arrangement starts right after it.
    int start = 0, bestGap = -1;
    for (int i = 0; i < m; ++i) {
        const int gap = m == 1 ? 12 : (pcs[(i + 1) % m] - pcs[i] + 12) % 12;
        if (gap > bestGap) { bestGap = gap; start = (i + 1) % m; }
    }
    int rootPos = 0;
    for (int k = 0; k < m; ++k) {
        const int i = (start + k) % m;
        iv[k] = pcs[i] + (i < start ? 12 : 0);
        if (pcs[i] == 0) rootPos = iv[k];
    }
    for (int k = 0; k < m; ++k) iv[k] -= rootPos;
    return m;
}

// Spread: root | fifth +1 oct | third +2 oct | remaining tones (or root) +3 oct.
int spreadVoicing(int* iv, int n) {
    int pcs[12];
    const int m = pitchClasses(iv, n, pcs);
    bool used[12] = {};
    int order[12];
    int t = 0;
    order[t++] = 0; used[0] = true;
    auto take = [&](std::initializer_list<int> prefs) {
        for (int c : prefs)
            for (int k = 0; k < m; ++k)
                if (pcs[k] == c && !used[c]) { order[t++] = c; used[c] = true; return; }
    };
    take({7, 6, 8});           // fifth
    take({4, 3, 2, 5});        // third (or sus note)
    for (int k = 0; k < m; ++k) if (!used[pcs[k]]) { order[t++] = pcs[k]; used[pcs[k]] = true; }
    const int count = std::max(t, 4);
    for (int k = 0; k < count; ++k) iv[k] = order[k % t] + 12 * std::min(k, 3);
    return count;
}

} // namespace

int detail::chordNotes(int note, int root, Scale scale, const ChordSettings& cs, int* out, int maxOut) {
    if (maxOut <= 0) return 0;
    note = std::clamp(note, 0, 127);
    // Follow off: chord root = sung pitch class in the fixed octave (C4 = 60 convention).
    const int base = cs.follow ? note
                               : std::clamp(12 * (std::clamp(cs.octave, -1, 9) + 1) + pc(note), 0, 127);
    if (scale == Scale::Custom) scale = Scale::Chromatic;
    const std::vector<int>& steps = scaleSteps(scale);
    const int rel = pc(note - root);

    // Scale degree of the sung note (index into cs.degree).
    int stepIdx = -1;
    for (size_t i = 0; i < steps.size(); ++i) if (steps[i] == rel) { stepIdx = int(i); break; }
    const bool heptatonic = steps.size() == 7;
    const bool diatonic = heptatonic && stepIdx >= 0;
    const int degree = diatonic ? stepIdx : kDegreeOfInterval[rel];
    auto scaleThird = [&](int k) {   // interval of the k-th stacked scale third above the sung degree
        const int j = stepIdx + 2 * k;
        return steps[size_t(j % 7)] + 12 * (j / 7) - steps[size_t(stepIdx)];
    };

    ChordQuality q = cs.degree[std::clamp(degree, 0, 6)];
    int iv[16];
    int n = 0;
    if (q == ChordQuality::Auto || q == ChordQuality::Auto7 || q >= ChordQuality::Count) {
        const bool seventh = q == ChordQuality::Auto7;
        if (diatonic) {
            // Stack scale thirds: degrees d, d+2, d+4 (, d+6).
            iv[0] = 0;
            n = seventh ? 4 : 3;
            for (int k = 1; k < n; ++k) iv[k] = scaleThird(k);
        } else {
            // Non-heptatonic / chromatic / out-of-scale: major triad, or minor when the scale has
            // a minor but no major third above the sung note (e.g. minor pentatonic, blues).
            const bool maj3 = inScale(note + 4, root, scale);
            const bool min3 = inScale(note + 3, root, scale);
            n = qualityIntervals((!maj3 && min3) ? ChordQuality::Minor : ChordQuality::Major, iv);
            if (seventh) iv[n++] = (!inScale(note + 10, root, scale) && inScale(note + 11, root, scale)) ? 11 : 10;
        }
    } else {
        n = qualityIntervals(q, iv);
    }

    // Voicing on root-position intervals.
    switch (cs.voicing) {
        case Voicing::Cluster: {
            // Diatonic 2nd above the chord root (whole step outside heptatonic scales).
            const int second = diatonic ? (steps[size_t((stepIdx + 1) % 7)] - steps[size_t(stepIdx)] + 12) % 12 : 2;
            n = clusterVoicing(iv, n, second);
            break;
        }
        case Voicing::Spread: n = spreadVoicing(iv, n); break;
        default: break;
    }
    std::sort(iv, iv + n);

    // Inversion k: the bass becomes the k-th chord tone. Done by dropping the top (n - k) notes an
    // octave (rather than raising the bottom ones) so the chord root itself stays in the chord.
    if (cs.voicing != Voicing::Cluster) {
        const int inv = std::clamp(cs.inversion, 0, 3) % n;
        const int drops = inv > 0 ? n - inv : 0;
        for (int k = 0; k < drops; ++k) { iv[n - 1] -= 12; std::sort(iv, iv + n); }
    }

    if (cs.includeRootBass) {
        int bass = iv[0] - 12;
        bass -= pc(bass);                         // root pitch class, below the lowest note
        iv[n++] = bass;
    }

    // Absolute notes, folded into 0..127 by octaves, deduplicated, ascending.
    int count = 0;
    for (int k = 0; k < n && count < maxOut; ++k) {
        int v = base + iv[k];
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
    int buf[16];
    const int n = detail::chordNotes(note, root, scale, cs, buf, 16);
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
        case ChordQuality::Auto7: return "Auto 7th";
        case ChordQuality::Add9:  return "Add9";
        case ChordQuality::MinAdd9: return "MinAdd9";
        case ChordQuality::Maj9:  return "Maj9";
        case ChordQuality::Min9:  return "Min9";
        case ChordQuality::HalfDim7: return "HalfDim7";
        default:                  return "?";
    }
}

const char* voicingName(Voicing v) {
    switch (v) {
        case Voicing::Block:   return "Block";
        case Voicing::Cluster: return "Cluster";
        case Voicing::Spread:  return "Spread";
        default:               return "?";
    }
}

const char* chordPresetName(ChordPreset p) {
    switch (p) {
        case ChordPreset::Triads:      return "Triads";
        case ChordPreset::Sevenths:    return "Sevenths";
        case ChordPreset::PopBasic:    return "Pop Basic";
        case ChordPreset::PopAdvanced: return "Pop Advanced";
        case ChordPreset::Custom:      return "Custom";
        default:                       return "?";
    }
}

void chordPresetDegrees(ChordPreset p, Scale scale, ChordQuality out[7]) {
    using Q = ChordQuality;
    // Every chord below is diatonic to its key.
    static const Q kMajorBasic[7] = {Q::Major, Q::Min7, Q::Minor, Q::Add9, Q::Major, Q::Min7, Q::Dim};          // I ii7 iii IVadd9 V vi7 vii°
    static const Q kMajorAdv[7]   = {Q::Add9, Q::Min9, Q::Min7, Q::Maj7, Q::Sus4, Q::Min7, Q::HalfDim7};      // Iadd9 ii9 iii7 IVmaj7 Vsus4 vi7 viiø7
    static const Q kMinorBasic[7] = {Q::Minor, Q::Dim, Q::Major, Q::Min7, Q::Min7, Q::Add9, Q::Major};        // i ii° III iv7 v7 VIadd9 VII
    static const Q kMinorAdv[7]   = {Q::MinAdd9, Q::HalfDim7, Q::Maj7, Q::Min9, Q::Sus4, Q::Maj9, Q::Add9};   // i(add9) iiø7 IIImaj7 iv9 vsus4 VImaj9 VIIadd9
    const Q* table = nullptr;
    Q fill = Q::Auto;
    switch (p) {
        case ChordPreset::Triads:   fill = Q::Auto; break;
        case ChordPreset::Sevenths: fill = Q::Auto7; break;
        case ChordPreset::PopBasic:
            if (scale == Scale::Major) table = kMajorBasic;
            else if (scale == Scale::NaturalMinor) table = kMinorBasic;
            else fill = Q::Auto;
            break;
        case ChordPreset::PopAdvanced:
            if (scale == Scale::Major) table = kMajorAdv;
            else if (scale == Scale::NaturalMinor) table = kMinorAdv;
            else fill = Q::Auto7;
            break;
        default: return;   // Custom: keep the user's table
    }
    for (int d = 0; d < 7; ++d) out[d] = table ? table[d] : fill;
}

} // namespace vox
