#include "PluginLogic.h"
#include "ParamIDs.h"
#include "vox/Engine.h"
#include "vox/NoteTracker.h"
#include "vox/PitchTracker.h"

#include <algorithm>
#include <cmath>

namespace voxcue::logic {

namespace {
const char* const kNoteNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
inline int pcOf(int n) { return ((n % 12) + 12) % 12; }
vox::Scale scaleFromIndex(int i) { return vox::Scale(juce::jlimit(0, int(vox::Scale::Count) - 1, i)); }
} // namespace

//==============================================================================
int effectiveChordChannel(int noteChannel, int chordChannelParam) {
    return chordChannelParam <= 0 ? juce::jlimit(1, 16, noteChannel) : juce::jlimit(1, 16, chordChannelParam);
}

void applyCaptureMode(capture::Settings& s, int mode, int noteChannel, int chordChannelParam, int triggerChannel,
                      bool chordsOn) {
    mode = juce::jlimit(0, 3, mode);
    s.pitchChannel = juce::jlimit(1, 16, noteChannel);
    s.chordChannel = effectiveChordChannel(noteChannel, chordChannelParam);
    s.triggerChannel = juce::jlimit(1, 16, triggerChannel);
    s.capturePitch = mode == 0 || mode == 1;
    s.captureChords = chordsOn && (mode == 0 || mode == 2);
    s.captureTriggers = mode == 0 || mode == 3;
}

//==============================================================================
uint16_t activeMask(int scaleIndex, int root, int customMaskParam) {
    return vox::effectiveMask(scaleFromIndex(scaleIndex), juce::jlimit(0, 11, root),
                              uint16_t(customMaskParam & vox::kChromaticMask));
}

uint16_t toggledCustomMask(int scaleIndex, int root, int customMaskParam, int pitchClass) {
    const uint16_t base = activeMask(scaleIndex, root, customMaskParam);
    const uint16_t next = uint16_t(base ^ (1u << pcOf(pitchClass)));
    return next == 0 ? base : next;
}

bool maskIsMinor(uint16_t mask, int root) {
    const bool m3 = ((unsigned(mask) >> unsigned(pcOf(root + 3))) & 1u) != 0;
    const bool M3 = ((unsigned(mask) >> unsigned(pcOf(root + 4))) & 1u) != 0;
    return m3 && !M3;
}

juce::String maskNoteNames(uint16_t mask) {
    juce::StringArray a;
    for (int k = 0; k < 12; ++k)
        if ((mask >> k) & 1u) a.add(kNoteNames[k]);
    return a.joinIntoString(" ");
}

juce::String keyName(int root, int scaleIndex) {
    return juce::String(kNoteNames[pcOf(root)]) + " " + vox::scaleName(scaleFromIndex(scaleIndex));
}

bool chordScale(int scaleIndex, int root, int customMaskParam, vox::Scale& scale, int& chordRoot) {
    const auto sc = scaleFromIndex(scaleIndex);
    root = pcOf(root);
    if (sc != vox::Scale::Custom) {
        scale = sc;
        chordRoot = root;
        return true;
    }
    const uint16_t mask = uint16_t(customMaskParam & vox::kChromaticMask);
    if (mask == 0) {   // empty custom mask = chromatic
        scale = vox::Scale::Chromatic;
        chordRoot = root;
        return true;
    }
    return vox::matchBuiltinScale(mask, root, scale, chordRoot);
}

//==============================================================================
juce::String chordSuffix(const int* iv, int n) {
    int set = 0;
    for (int k = 0; k < n; ++k) set |= 1 << pcOf(iv[k] - iv[0]);
    auto S = [](std::initializer_list<int> pcs) {
        int m = 0;
        for (int p : pcs) m |= 1 << p;
        return m;
    };
    struct Entry { int set; const char* suffix; };
    const Entry table[] = {
        {S({0, 4, 7}), ""},         {S({0, 3, 7}), "m"},          {S({0, 3, 6}), "dim"},
        {S({0, 4, 8}), "+"},        {S({0, 2, 7}), "sus2"},       {S({0, 5, 7}), "sus4"},
        {S({0, 4, 7, 11}), "maj7"}, {S({0, 3, 7, 10}), "m7"},     {S({0, 4, 7, 10}), "7"},
        {S({0, 7}), "5"},           {S({0, 2, 4, 7}), "add9"},    {S({0, 2, 3, 7}), "m(add9)"},
        {S({0, 2, 4, 7, 11}), "maj9"}, {S({0, 2, 3, 7, 10}), "m9"}, {S({0, 3, 6, 10}), "m7b5"},
        {S({0, 3, 6, 9}), "dim7"},  {S({0, 3, 7, 11}), "m(maj7)"}, {S({0, 4, 8, 11}), "+maj7"},
        {S({0, 4, 8, 10}), "+7"},   {S({0, 4, 6, 10}), "7b5"},    {S({0, 2, 4, 7, 10}), "9"},
        {S({0, 4, 6, 11}), "maj7b5"}, {S({0, 2, 3, 6}), "dim(add9)"}, {S({0, 1, 3, 7}), "m(addb9)"},
        {S({0, 1, 4, 7}), "(addb9)"}, {S({0, 1, 3, 7, 10}), "m7b9"}, {S({0, 1, 3, 6, 10}), "m7b5b9"},
        {S({0, 2, 3, 6, 10}), "m9b5"}, {S({0, 2, 4, 7, 9}), "6/9"},
    };
    for (const auto& e : table)
        if (e.set == set) return e.suffix;
    return "(?)";
}

juce::String chordDegreeLabel(int degree, int root, vox::Scale scale, vox::ChordQuality quality) {
    static const char* const romanUpper[7] = {"I", "II", "III", "IV", "V", "VI", "VII"};
    static const char* const romanLower[7] = {"i", "ii", "iii", "iv", "v", "vi", "vii"};
    const juce::String dash = juce::String::fromUTF8(" \xe2\x80\x93 ");
    degree = juce::jlimit(0, 6, degree);
    const auto& steps = vox::scaleSteps(scale);
    if (steps.size() != 7 || scale == vox::Scale::Custom)
        return juce::String(romanUpper[degree]) + dash + vox::chordQualityName(quality);

    vox::ChordSettings cs;
    for (auto& q : cs.degree) q = quality;
    cs.voicing = vox::Voicing::Block;
    cs.inversion = 0;
    cs.includeRootBass = false;
    cs.follow = true;
    const int chordRoot = 60 + pcOf(root) + steps[size_t(degree)];
    const auto notes = vox::chordFor(chordRoot, pcOf(root), scale, cs);
    int iv[16];
    int n = 0;
    for (int v : notes)
        if (n < 16) iv[n++] = v - chordRoot;
    // chordFor sorts ascending; make sure the chord root comes first.
    for (int k = 0; k < n; ++k)
        if (iv[k] == 0) std::swap(iv[0], iv[k]);
    const juce::String suffix = n > 0 ? chordSuffix(iv, n) : juce::String("?");

    int set = 0;
    for (int k = 0; k < n; ++k) set |= 1 << pcOf(iv[k]);
    const bool minor3 = (set & (1 << 3)) != 0 && (set & (1 << 4)) == 0;
    juce::String roman, rsuf;
    if (minor3) {
        roman = romanLower[degree];
        if (suffix == "dim") rsuf = juce::String::fromUTF8("\xc2\xb0");
        else if (suffix == "dim7") rsuf = juce::String::fromUTF8("\xc2\xb0" "7");
        else if (suffix == "m7b5") rsuf = juce::String::fromUTF8("\xc3\xb8" "7");
        else rsuf = suffix.startsWith("m") ? suffix.substring(1) : suffix;
    } else {
        roman = romanUpper[degree];
        rsuf = suffix;
    }
    return roman + rsuf + dash + kNoteNames[pcOf(chordRoot)] + suffix;
}

void presetDegreeValues(int preset, vox::Scale scale, int out[7]) {
    vox::ChordQuality q[7];
    for (auto& x : q) x = vox::ChordQuality::Auto;
    vox::chordPresetDegrees(vox::ChordPreset(juce::jlimit(0, int(vox::ChordPreset::Count) - 1, preset)), scale, q);
    for (int d = 0; d < 7; ++d) out[d] = int(q[d]);
}

ChordPresetSync::Action ChordPresetSync::update(int preset, vox::Scale scale, const int degrees[7]) {
    Action a;
    const int custom = int(vox::ChordPreset::Custom);
    auto matches = [&](int p) {
        if (p == custom) return true;
        int t[7];
        presetDegreeValues(p, scale, t);
        return std::equal(t, t + 7, degrees);
    };
    if (!known) {
        known = true;
        lastPreset = preset;
        lastScale = scale;
        std::copy(degrees, degrees + 7, lastDeg);
        if (!matches(preset)) {
            a.setCustom = true;
            lastPreset = custom;
        }
        return a;
    }
    if (preset != lastPreset || (scale != lastScale && preset != custom)) {
        lastPreset = preset;
        lastScale = scale;
        if (preset != custom) {
            presetDegreeValues(preset, scale, a.degrees);
            a.writeDegrees = !std::equal(a.degrees, a.degrees + 7, degrees);
            std::copy(a.degrees, a.degrees + 7, lastDeg);
        } else {
            std::copy(degrees, degrees + 7, lastDeg);
        }
        return a;
    }
    lastScale = scale;
    if (!std::equal(degrees, degrees + 7, lastDeg)) {
        std::copy(degrees, degrees + 7, lastDeg);
        if (!matches(preset)) {
            a.setCustom = true;
            lastPreset = custom;
        }
    }
    return a;
}

//==============================================================================
CalibrationParams calibrationParams(const vox::CalibrationResult& r) {
    CalibrationParams p;
    p.inputGainDb = juce::jlimit(-24.0f, 24.0f, r.suggestedInputGainDb);
    p.noteGateDb = juce::jlimit(-90.0f, 0.0f, r.suggestedPitchGateDb);
    p.trigGateDb = juce::jlimit(-90.0f, 0.0f, r.suggestedTriggerGateDb);
    p.exprFloorDb = juce::jlimit(-90.0f, -10.0f, r.suggestedExprFloorDb);
    p.exprCeilDb = juce::jlimit(-40.0f, 0.0f, r.suggestedExprCeilDb);
    if (p.exprCeilDb < p.exprFloorDb + 6.0f) p.exprCeilDb = juce::jmin(0.0f, p.exprFloorDb + 6.0f);
    p.setTrigSensitivity = r.eventCount >= kMinCalibrationEvents;
    p.trigSensitivity = juce::jlimit(0.0f, 1.0f, r.suggestedTriggerSensitivity);
    return p;
}

//==============================================================================
namespace {
juce::XmlElement* findParam(const juce::XmlElement& state, const juce::String& id) {
    for (auto* c : state.getChildWithTagNameIterator("PARAM"))
        if (c->getStringAttribute("id") == id) return c;
    return nullptr;
}
void addParam(juce::XmlElement& state, const juce::String& id, float value) {
    auto* e = state.createNewChildElement("PARAM");
    e->setAttribute("id", id);
    e->setAttribute("value", double(value));
}
} // namespace

float stateParam(const juce::XmlElement& state, const juce::String& id, float fallback) {
    if (auto* p = findParam(state, id)) return float(p->getDoubleAttribute("value", double(fallback)));
    return fallback;
}

int migrateLegacyState(juce::XmlElement& state) {
    int added = 0;
    // Round 1-2: one "Vowels on" switch for the three vowel dials.
    if (findParam(state, pid::vowelOn) != nullptr && findParam(state, pid::aOn) == nullptr) {
        const float v = stateParam(state, pid::vowelOn, 1.0f) >= 0.5f ? 1.0f : 0.0f;
        for (const char* id : {pid::aOn, pid::eOn, pid::oOn})
            if (findParam(state, id) == nullptr) { addParam(state, id, v); ++added; }
    }
    // Before Stickiness existed, hysteresis/min note were set directly: keep a hand-tuned feel.
    if (findParam(state, pid::stickiness) == nullptr && findParam(state, pid::pitchAdvanced) == nullptr) {
        const vox::NoteSettings ns;
        const float h = stateParam(state, pid::hysteresis, ns.hysteresisCents);
        const float m = stateParam(state, pid::minNoteMs, ns.minNoteMs);
        if (std::abs(h - ns.hysteresisCents) > 0.5f || std::abs(m - ns.minNoteMs) > 0.5f) {
            addParam(state, pid::pitchAdvanced, 1.0f);
            ++added;
        }
    }
    // Before chord presets existed, any non-Auto degree means a hand-made table.
    if (findParam(state, pid::chordPreset) == nullptr) {
        bool allAuto = true;
        for (int d = 0; d < 7; ++d) allAuto = allAuto && juce::roundToInt(stateParam(state, pid::degree(d), 0.0f)) == 0;
        if (!allAuto) {
            addParam(state, pid::chordPreset, float(int(vox::ChordPreset::Custom)));
            ++added;
        }
    }
    // Round 5: Auto key is on by default for new instances. States saved before it existed keep it off.
    if (findParam(state, pid::autoKey) == nullptr) {
        addParam(state, pid::autoKey, 0.0f);
        ++added;
    }
    return added;
}

//==============================================================================
vox::VoiceRange voiceRangeFromParam(int range) {
    return vox::VoiceRange(juce::jlimit(0, vox::kNumVoiceRanges - 1, range));
}

double voiceRangeLatencyMs(int range, double sampleRate) {
    if (!(sampleRate > 0.0)) sampleRate = 48000.0;
    return 1000.0 * double(vox::PitchTracker::latencySamplesFor(voiceRangeFromParam(range), sampleRate)) / sampleRate;
}

juce::String voiceRangeDescription(int range) {
    const auto r = voiceRangeFromParam(range);
    float lo = 0.0f, hi = 0.0f;
    vox::voiceRangeHz(r, lo, hi);
    return juce::String(vox::voiceRangeName(r)) + " (" + juce::String(juce::roundToInt(lo)) + "-"
           + juce::String(juce::roundToInt(hi)) + " Hz)";
}

float stickinessForRangeChange(int oldRange, int newRange, float currentStickiness) {
    const float oldDef = vox::Engine::defaultStickiness(voiceRangeFromParam(oldRange));
    const float newDef = vox::Engine::defaultStickiness(voiceRangeFromParam(newRange));
    if (std::abs(oldDef - newDef) < 1.0e-4f) return -1.0f;
    if (std::abs(currentStickiness - oldDef) > 0.005f) return -1.0f;   // touched by the user
    return newDef;
}

} // namespace voxcue::logic
