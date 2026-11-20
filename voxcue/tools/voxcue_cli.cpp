// voxcue-cli: offline VoxCue run over a WAV file -> Standard MIDI File + summary.
//
//   voxcue-cli input.wav [-o out.mid] [--pitch] [--triggers] [--expr] [options]
//
// Runs vox::Engine exactly as the plugin does (block-wise, default 256-sample blocks), so it is useful for testing
// your own recordings and for regression tests. See printUsage() for every option.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "VoxIO.h"
#include "vox/Engine.h"

namespace fs = std::filesystem;
using namespace vox;

namespace {

void printUsage() {
    std::printf(
        "usage: voxcue-cli <input.wav> [options]\n"
        "\n"
        "Sections (default: --pitch if none given)\n"
        "  --pitch                 pitch -> notes (channel 1)\n"
        "  --triggers              trained beatbox triggers (channel 10); needs --train-dir or --load-triggers\n"
        "  --expr                  expression CCs (ENV 11, A 20, E 21, O 22 on channel 1)\n"
        "\n"
        "Pitch options\n"
        "  --scale <name>          chromatic, major, minor, harmonic-minor, melodic-minor, dorian, phrygian, lydian,\n"
        "                          mixolydian, locrian, major-pentatonic, minor-pentatonic, blues, whole-tone,\n"
        "                          phrygian-dominant (default chromatic)\n"
        "  --root <note>           key root: C, C#, Db, D ... B (default C)\n"
        "  --auto-key              detect the key while singing (overrides --scale/--root once locked)\n"
        "  --octave <n>            output octave shift -3..3\n"
        "  --stickiness <0..1>     note stickiness (0.5 = default behaviour)\n"
        "  --range <preset>        pitch range: full (60-1200 Hz, default), bass, baritone, tenor, alto, soprano,\n"
        "                          instrument (40-2000 Hz, instrument note defaults). Higher ranges = shorter window\n"
        "                          (latency: full 33 ms, tenor 20 ms, alto 17 ms, soprano 13 ms at 48 kHz)\n"
        "  --bend off|exact|assisted   pitch-bend mode (default off); --bend-range <semis> (default 2)\n"
        "  --chords                chord generator on; --chord-preset triads|sevenths|pop-basic|pop-advanced;\n"
        "                          --voicing block|cluster|spread; --chord-channel <1..16> (default: melody channel)\n"
        "  --fixed-velocity <v>    fixed note velocity instead of level-following\n"
        "\n"
        "Trigger options\n"
        "  --train-dir <dir>       dir with one sub-folder per slot (e.g. kick/ snare/ hat/), each holding WAV\n"
        "                          examples (one or several hits per file). Up to 8 slots, sorted by name.\n"
        "  --load-triggers <file>  load trained slots saved with --save-triggers\n"
        "  --save-triggers <file>  save the trained slots (TriggerEngine::serialize format)\n"
        "  --window <ms>           trigger feature window 8..25 (default 12)\n"
        "  --sensitivity <0..1>    trigger sensitivity (default 0.5); --min-match <0..1> (default 0.3)\n"
        "  --ignore-sung on|off    ignore onsets of sung syllables while a stable sung tone is heard (default on)\n"
        "\n"
        "General\n"
        "  -o, --out <file.mid>    output MIDI file (default: input name with .mid)\n"
        "  --gain <dB>             input gain (default 0)\n"
        "  --block <n>             processing block size (default 256)\n"
        "  --no-compensate         keep events at their real-time output position (default: shift each section's\n"
        "                          events earlier by its reported latency, as a DAW's delay compensation would)\n"
        "  --events                print every note (time, note, velocity, length)\n"
        "  -h, --help              this text\n"
        "\n"
        "Output: format-1 SMF, 960 PPQ, 120 bpm; tracks: Pitch, Chords (if on another channel), Triggers, Expression.\n");
}

std::string norm(std::string s) {
    std::string r;
    for (char c : s) if (std::isalnum(static_cast<unsigned char>(c))) r += char(std::tolower(static_cast<unsigned char>(c)));
    return r;
}

bool parseScale(const std::string& s, Scale& out) {
    const std::string n = norm(s);
    if (n == "minor" || n == "aeolian") { out = Scale::NaturalMinor; return true; }
    if (n == "ionian") { out = Scale::Major; return true; }
    for (int i = 0; i < kNumBuiltinScales; ++i)
        if (norm(scaleName(Scale(i))) == n) { out = Scale(i); return true; }
    return false;
}

bool parseRoot(const std::string& s, int& pc) {
    if (s.empty()) return false;
    static const int base[7] = {9, 11, 0, 2, 4, 5, 7};   // A..G
    const char c = char(std::toupper(static_cast<unsigned char>(s[0])));
    if (c < 'A' || c > 'G') return false;
    int v = base[c - 'A'];
    for (size_t i = 1; i < s.size(); ++i) {
        if (s[i] == '#') ++v;
        else if (s[i] == 'b' || s[i] == 'B') --v;
        else return false;
    }
    pc = ((v % 12) + 12) % 12;
    return true;
}

const char* kNoteNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
std::string noteName(int m) { return std::string(kNoteNames[((m % 12) + 12) % 12]) + std::to_string(m / 12 - 1); }

int defaultTriggerNote(const std::string& name, int index) {
    const std::string n = norm(name);
    static const std::pair<const char*, int> map[] = {
        {"kick", 36}, {"bd", 36}, {"bass", 36}, {"snare", 38}, {"sd", 38}, {"rim", 37}, {"clap", 39},
        {"openhat", 46}, {"ohat", 46}, {"oh", 46}, {"hat", 42}, {"hihat", 42}, {"hh", 42}, {"closedhat", 42},
        {"tom", 45}, {"crash", 49}, {"ride", 51}, {"cowbell", 56}, {"click", 75}, {"perc", 39}};
    for (const auto& m : map) if (n == m.first) return m.second;
    for (const auto& m : map) if (n.find(m.first) != std::string::npos) return m.second;
    static const int fallback[8] = {36, 38, 42, 46, 39, 45, 49, 37};
    return fallback[index & 7];
}

void runBlocks(TriggerEngine& te, const std::vector<float>& x, int block) {
    MidiOut sink;
    for (size_t p = 0; p < x.size(); p += size_t(block)) {
        sink.clear();
        te.process(x.data() + p, int(std::min<size_t>(size_t(block), x.size() - p)), sink);
    }
}

// Trains slots from <dir>/<slot>/*.wav. Each file is played through the trigger engine in training mode; a file in
// which no onset was found is added as one example via featuresFor() starting 2 ms before its first loud sample.
bool trainFromDir(Engine& eng, const std::string& dir, double sr, float gainDb, int block) {
    std::vector<fs::path> slotDirs;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(dir, ec)) if (e.is_directory()) slotDirs.push_back(e.path());
    if (ec) { std::fprintf(stderr, "error: cannot read train dir %s: %s\n", dir.c_str(), ec.message().c_str()); return false; }
    std::sort(slotDirs.begin(), slotDirs.end());
    if (slotDirs.empty()) { std::fprintf(stderr, "error: %s has no slot sub-folders\n", dir.c_str()); return false; }
    if (slotDirs.size() > size_t(kMaxTriggerSlots)) {
        std::fprintf(stderr, "warning: %zu slot folders, only the first %d are used\n", slotDirs.size(), kMaxTriggerSlots);
        slotDirs.resize(size_t(kMaxTriggerSlots));
    }
    TriggerEngine& te = eng.triggers;
    te.settings.examplesPerPass = kMaxTriggerExamples;
    const float g = std::pow(10.0f, gainDb / 20.0f);
    for (size_t s = 0; s < slotDirs.size(); ++s) {
        const int slot = int(s);
        TriggerSlot& ts = te.slots[slot];
        ts.name = slotDirs[s].filename().string();
        ts.note = defaultTriggerNote(ts.name, slot);
        te.clearSlot(slot);
        std::vector<fs::path> files;
        for (const auto& e : fs::directory_iterator(slotDirs[s], ec)) {
            std::string ext = e.path().extension().string();
            for (auto& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
            if (e.is_regular_file() && ext == ".wav") files.push_back(e.path());
        }
        std::sort(files.begin(), files.end());
        int viaFallback = 0;
        for (const auto& f : files) {
            if (te.examplesIn(slot) >= kMaxTriggerExamples) break;
            voxio::Wav w;
            std::string err;
            if (!voxio::readWav(f.string(), w, err)) { std::fprintf(stderr, "warning: %s: %s (skipped)\n", f.string().c_str(), err.c_str()); continue; }
            std::vector<float> x = voxio::resampleLinear(w.mono, w.sampleRate, sr);
            for (auto& v : x) v *= g;
            std::vector<float> sig(size_t(0.15 * sr), 0.0f);
            sig.insert(sig.end(), x.begin(), x.end());
            sig.insert(sig.end(), size_t(0.4 * sr), 0.0f);
            te.reset();
            te.armTraining(slot);
            runBlocks(te, sig, block);
            const int got = te.examplesThisPass();
            te.armTraining(-1);
            if (got == 0 && !x.empty()) {
                float peak = 0;
                for (float v : x) peak = std::max(peak, std::fabs(v));
                size_t on = 0;
                while (on < x.size() && std::fabs(x[on]) < 0.1f * peak) ++on;
                const size_t pre = size_t(0.002 * sr);
                on = on > pre ? on - pre : 0;
                if (peak > 0) {
                    ts.examples.push_back(te.featuresFor(x.data() + on, int(x.size() - on)));
                    ts.trainedWindowMs = te.settings.windowMs;
                    ++viaFallback;
                }
            }
        }
        std::printf("trained slot %d '%s' -> note %d (%s): %d examples from %zu files%s\n", slot, ts.name.c_str(), ts.note,
                    noteName(ts.note).c_str(), te.examplesIn(slot), files.size(),
                    viaFallback ? (" (" + std::to_string(viaFallback) + " via whole-file features)").c_str() : "");
    }
    te.reset();
    return true;
}

struct Args {
    std::string in, out, trainDir, loadTrig, saveTrig;
    bool pitch = false, trig = false, expr = false, chords = false, autoKey = false, compensate = true, events = false;
    Scale scale = Scale::Chromatic;
    int root = 0, octave = 0, bendRange = 2, chordChannel = 0, block = 256, fixedVel = -1;
    BendMode bend = BendMode::Off;
    ChordPreset preset = ChordPreset::Triads;
    Voicing voicing = Voicing::Block;
    VoiceRange range = VoiceRange::Full;
    bool ignoreSung = true;
    float gain = 0, stickiness = -1, window = kTriggerDefaultWindowMs, sens = 0.5f, minMatch = 0.3f;
};

bool parseArgs(int argc, char** argv, Args& a) {
    auto need = [&](int& i) -> const char* {
        if (i + 1 >= argc) { std::fprintf(stderr, "error: %s needs a value\n", argv[i]); return nullptr; }
        return argv[++i];
    };
    for (int i = 1; i < argc; ++i) {
        const std::string s = argv[i];
        const char* v = nullptr;
        if (s == "-h" || s == "--help") { printUsage(); std::exit(0); }
        else if (s == "--pitch") a.pitch = true;
        else if (s == "--triggers") a.trig = true;
        else if (s == "--expr") a.expr = true;
        else if (s == "--chords") a.chords = true;
        else if (s == "--auto-key") a.autoKey = true;
        else if (s == "--no-compensate") a.compensate = false;
        else if (s == "--events") a.events = true;
        else if (s == "-o" || s == "--out") { if (!(v = need(i))) return false; a.out = v; }
        else if (s == "--train-dir") { if (!(v = need(i))) return false; a.trainDir = v; }
        else if (s == "--load-triggers") { if (!(v = need(i))) return false; a.loadTrig = v; }
        else if (s == "--save-triggers") { if (!(v = need(i))) return false; a.saveTrig = v; }
        else if (s == "--scale") { if (!(v = need(i))) return false; if (!parseScale(v, a.scale)) { std::fprintf(stderr, "error: unknown scale '%s'\n", v); return false; } }
        else if (s == "--root") { if (!(v = need(i))) return false; if (!parseRoot(v, a.root)) { std::fprintf(stderr, "error: bad root '%s'\n", v); return false; } }
        else if (s == "--octave") { if (!(v = need(i))) return false; a.octave = std::clamp(std::atoi(v), -3, 3); }
        else if (s == "--stickiness") { if (!(v = need(i))) return false; a.stickiness = std::clamp(float(std::atof(v)), 0.0f, 1.0f); }
        else if (s == "--bend-range") { if (!(v = need(i))) return false; a.bendRange = std::clamp(std::atoi(v), 1, 24); }
        else if (s == "--chord-channel") { if (!(v = need(i))) return false; a.chordChannel = std::clamp(std::atoi(v), 0, 16); }
        else if (s == "--fixed-velocity") { if (!(v = need(i))) return false; a.fixedVel = std::clamp(std::atoi(v), 1, 127); }
        else if (s == "--block") { if (!(v = need(i))) return false; a.block = std::clamp(std::atoi(v), 1, 8192); }
        else if (s == "--gain") { if (!(v = need(i))) return false; a.gain = float(std::atof(v)); }
        else if (s == "--window") { if (!(v = need(i))) return false; a.window = std::clamp(float(std::atof(v)), kTriggerWindowMinMs, kTriggerWindowMaxMs); }
        else if (s == "--sensitivity") { if (!(v = need(i))) return false; a.sens = std::clamp(float(std::atof(v)), 0.0f, 1.0f); }
        else if (s == "--min-match") { if (!(v = need(i))) return false; a.minMatch = std::clamp(float(std::atof(v)), 0.0f, 1.0f); }
        else if (s == "--bend") {
            if (!(v = need(i))) return false;
            const std::string m = norm(v);
            if (m == "off") a.bend = BendMode::Off;
            else if (m == "exact" || m == "trubend") a.bend = BendMode::Exact;
            else if (m == "assisted" || m == "intellibend") a.bend = BendMode::Assisted;
            else { std::fprintf(stderr, "error: --bend must be off, exact or assisted\n"); return false; }
        } else if (s == "--chord-preset") {
            if (!(v = need(i))) return false;
            const std::string m = norm(v);
            bool ok = false;
            for (int p = 0; p < int(ChordPreset::Custom); ++p) if (norm(chordPresetName(ChordPreset(p))) == m) { a.preset = ChordPreset(p); ok = true; }
            if (!ok) { std::fprintf(stderr, "error: unknown chord preset '%s'\n", v); return false; }
        } else if (s == "--voicing") {
            if (!(v = need(i))) return false;
            const std::string m = norm(v);
            bool ok = false;
            for (int p = 0; p < int(Voicing::Count); ++p) if (norm(voicingName(Voicing(p))) == m) { a.voicing = Voicing(p); ok = true; }
            if (!ok) { std::fprintf(stderr, "error: unknown voicing '%s'\n", v); return false; }
        } else if (s == "--range") {
            if (!(v = need(i))) return false;
            bool found = false;
            for (int k = 0; k < kNumVoiceRanges; ++k)
                if (norm(voiceRangeName(VoiceRange(k))) == norm(v)) { a.range = VoiceRange(k); found = true; }
            if (!found) { std::fprintf(stderr, "error: --range must be full, bass, baritone, tenor, alto, soprano or instrument\n"); return false; }
        } else if (s == "--ignore-sung") {
            if (!(v = need(i))) return false;
            const std::string o = norm(v);
            if (o == "on" || o == "1" || o == "yes") a.ignoreSung = true;
            else if (o == "off" || o == "0" || o == "no") a.ignoreSung = false;
            else { std::fprintf(stderr, "error: --ignore-sung must be on or off\n"); return false; }
        } else if (!s.empty() && s[0] == '-') { std::fprintf(stderr, "error: unknown option %s (see --help)\n", s.c_str()); return false; }
        else if (a.in.empty()) a.in = s;
        else { std::fprintf(stderr, "error: more than one input file given\n"); return false; }
    }
    if (a.in.empty()) { printUsage(); return false; }
    if (!a.pitch && !a.trig && !a.expr) a.pitch = true;
    if (a.out.empty()) a.out = fs::path(a.in).replace_extension(".mid").string();
    return true;
}

enum Source { kPitchSrc, kChordSrc, kTrigSrc, kExprSrc, kNumSrc };

struct NoteRec { double on, off; int note, vel, ch; };

} // namespace

int main(int argc, char** argv) {
    Args a;
    if (!parseArgs(argc, argv, a)) return 2;

    voxio::Wav w;
    std::string err;
    if (!voxio::readWav(a.in, w, err)) { std::fprintf(stderr, "error: %s: %s\n", a.in.c_str(), err.c_str()); return 1; }
    const double sr = w.sampleRate;
    std::printf("input: %s  %.0f Hz  %d ch  %d-bit %s  %.2f s\n", a.in.c_str(), sr, w.channels, w.bits, w.isFloat ? "float" : "PCM",
                double(w.mono.size()) / sr);

    Engine eng;
    eng.pitchOn = a.pitch;
    eng.triggersOn = a.trig;
    eng.expressionOn = a.expr;
    eng.inputGainDb = a.gain;
    eng.voiceRange = a.range;
    NoteSettings& ns = eng.notes.settings;
    ns.scale = a.scale;
    ns.root = a.root;
    ns.octaveShift = a.octave;
    ns.stickiness = a.stickiness;
    ns.bend = a.bend;
    ns.bendRangeSemis = a.bendRange;
    if (a.fixedVel > 0) { ns.dynamicVelocity = false; ns.fixedVelocity = a.fixedVel; }
    ns.chordsOn = a.chords;
    ns.chords.voicing = a.voicing;
    ns.chords.channel = a.chordChannel;
    applyChordPreset(ns.chords, a.preset, a.scale);
    eng.autoKey = a.autoKey;
    eng.triggers.settings.windowMs = a.window;
    eng.triggers.settings.sensitivity = a.sens;
    eng.triggers.settings.minMatch = a.minMatch;
    eng.triggers.settings.ignoreSung = a.ignoreSung;
    eng.prepare(sr, a.block);

    if (a.trig) {
        if (!a.loadTrig.empty()) {
            std::FILE* f = std::fopen(a.loadTrig.c_str(), "rb");
            std::string s;
            if (f) { char b[4096]; size_t n; while ((n = std::fread(b, 1, sizeof b, f)) > 0) s.append(b, n); std::fclose(f); }
            if (!f || !eng.triggers.deserialize(s)) { std::fprintf(stderr, "error: cannot load triggers from %s\n", a.loadTrig.c_str()); return 1; }
            eng.prepare(sr, a.block);   // re-apply the (possibly loaded) window
        }
        if (!a.trainDir.empty() && !trainFromDir(eng, a.trainDir, sr, a.gain, a.block)) return 1;
        int trained = 0;
        for (int s = 0; s < kMaxTriggerSlots; ++s) trained += eng.triggers.examplesIn(s) > 0 && !eng.triggers.needsRetrain(s);
        if (!trained) std::fprintf(stderr, "warning: --triggers without trained slots (use --train-dir or --load-triggers)\n");
        if (!a.saveTrig.empty()) {
            const std::string s = eng.triggers.serialize();
            if (!voxio::writeFile(a.saveTrig, std::vector<uint8_t>(s.begin(), s.end())))
                std::fprintf(stderr, "warning: cannot write %s\n", a.saveTrig.c_str());
        }
        {   // training feedback is recomputed on the audio thread: run one silent block so it is up to date
            std::vector<float> z(size_t(a.block), 0.0f);
            MidiOut sink;
            eng.triggers.process(z.data(), a.block, sink);
            eng.triggers.reset();
        }
        for (int s = 0; s < kMaxTriggerSlots; ++s) {
            if (eng.triggers.examplesIn(s) < 2) continue;
            const int c = eng.triggers.mostConfusedWith(s);
            std::printf("slot %d '%s': consistency %.2f", s, eng.triggers.slots[s].name.c_str(), double(eng.triggers.consistency(s)));
            if (c >= 0) std::printf(", most confused with '%s' (%.2f)", eng.triggers.slots[c].name.c_str(), double(eng.triggers.confusion(s, c)));
            std::printf("\n");
        }
    }

    const int chordCh = ns.chords.channel > 0 ? ns.chords.channel : ns.channel;
    const int trigCh = eng.triggers.settings.channel, exprCh = eng.expression.settings.channel;
    const int latPitch = a.pitch ? eng.pitch.latencySamples() : 0;
    const int latTrig = a.trig ? eng.triggers.latencySamples() : 0;
    int latSrc[kNumSrc] = {latPitch, latPitch, latTrig, 0};
    if (!a.compensate) for (int& l : latSrc) l = 0;

    // Run the engine block by block, collecting events with absolute sample positions.
    struct AbsEv { int64_t t; MidiEvent e; Source src; };
    std::vector<AbsEv> evs;
    MidiOut out;
    out.reserve(256);
    const std::vector<float>& x = w.mono;
    std::vector<float> tail(size_t(0.5 * sr), 0.0f);   // flush pending note-offs / decisions
    const size_t total = x.size() + tail.size();
    for (size_t p = 0; p < total; p += size_t(a.block)) {
        const int n = int(std::min<size_t>(size_t(a.block), total - p));
        const float* src;
        std::vector<float> tmp;
        if (p + size_t(n) <= x.size()) src = x.data() + p;
        else {
            tmp.assign(size_t(n), 0.0f);
            for (int i = 0; i < n; ++i) if (p + size_t(i) < x.size()) tmp[size_t(i)] = x[p + size_t(i)];
            src = tmp.data();
        }
        out.clear();
        eng.process(src, n, out);
        for (const auto& e : out) {
            const int ch = (e.status & 0x0F) + 1, type = e.status & 0xF0;
            Source s = kPitchSrc;
            if (a.trig && ch == trigCh && (type == 0x80 || type == 0x90)) s = kTrigSrc;
            else if (a.expr && ch == exprCh && type == 0xB0) s = kExprSrc;
            else if (a.chords && chordCh != ns.channel && ch == chordCh) s = kChordSrc;
            evs.push_back({int64_t(p) + e.sampleOffset, e, s});
        }
    }
    {
        out.clear();
        eng.allNotesOff(out, 0);
        for (const auto& e : out) {
            const int ch = (e.status & 0x0F) + 1;
            evs.push_back({int64_t(total), e, ch == trigCh && a.trig ? kTrigSrc : (a.chords && ch == chordCh && chordCh != ns.channel ? kChordSrc : kPitchSrc)});
        }
    }

    // Build tracks.
    const double ticksPerSec = 960.0 * 120.0 / 60.0;
    const char* trackNames[kNumSrc] = {"VoxCue Pitch", "VoxCue Chords", "VoxCue Triggers", "VoxCue Expression"};
    voxio::SmfTrack tracks[kNumSrc];
    for (int s = 0; s < kNumSrc; ++s) tracks[s].name = trackNames[s];
    std::vector<NoteRec> notes[kNumSrc];
    std::map<int, size_t> open[kNumSrc];   // (ch<<8|note) -> index into notes
    std::map<int, int> ccCount;
    int bends = 0;
    for (const auto& ae : evs) {
        const double t = double(std::max<int64_t>(0, ae.t - latSrc[ae.src])) / sr;
        const auto tick = uint32_t(std::lround(t * ticksPerSec));
        const MidiEvent& e = ae.e;
        tracks[ae.src].events.push_back({tick, {e.status, e.data1, e.data2}});
        const int type = e.status & 0xF0, ch = (e.status & 0x0F) + 1, key = ch << 8 | e.data1;
        if (type == 0x90 && e.data2 > 0) {
            open[ae.src][key] = notes[ae.src].size();
            notes[ae.src].push_back({t, -1, e.data1, e.data2, ch});
        } else if (type == 0x80 || (type == 0x90 && e.data2 == 0)) {
            auto it = open[ae.src].find(key);
            if (it != open[ae.src].end()) { notes[ae.src][it->second].off = t; open[ae.src].erase(it); }
        } else if (type == 0xB0) ++ccCount[e.data1];
        else if (type == 0xE0) ++bends;
    }
    std::vector<voxio::SmfTrack> used;
    for (int s = 0; s < kNumSrc; ++s) if (!tracks[s].events.empty()) used.push_back(tracks[s]);
    if (used.empty()) used.push_back(tracks[kPitchSrc]);
    if (!voxio::writeFile(a.out, voxio::buildSmf(used))) { std::fprintf(stderr, "error: cannot write %s\n", a.out.c_str()); return 1; }

    // Summary.
    std::printf("\n== VoxCue summary ==\n");
    std::printf("latency: pitch %.1f ms (range %s), triggers %.1f ms, engine %.1f ms (%s)\n", 1000.0 * eng.pitch.latencySamples() / sr,
                voiceRangeName(eng.voiceRange),
                a.trig ? 1000.0 * eng.triggers.latencySamples() / sr : 0.0, 1000.0 * eng.latencySamples() / sr,
                a.compensate ? "compensated in the MIDI file" : "not compensated");
    if (a.pitch) {
        const auto& v = notes[kPitchSrc];
        int lo = 127, hi = 0;
        double len = 0;
        for (const auto& n : v) { lo = std::min(lo, n.note); hi = std::max(hi, n.note); len += n.off - n.on; }
        std::printf("pitch: %zu notes", v.size());
        if (!v.empty()) std::printf(", range %s..%s, mean length %.0f ms", noteName(lo).c_str(), noteName(hi).c_str(), 1000.0 * len / double(v.size()));
        std::printf(", %d pitch-bend messages\n", bends);
        int r = eng.notes.settings.root;
        Scale sc = eng.notes.settings.scale;
        if (a.autoKey) {
            if (!eng.keyLocked()) { r = eng.uiKeyRoot.load(); sc = Scale(eng.uiKeyScale.load()); }
            std::printf("key: %s %s (auto key %s, confidence %.2f, %d distinct notes)\n", kNoteNames[r], scaleName(sc),
                        eng.keyLocked() ? "locked" : "best guess, not locked", double(eng.uiKeyConfidence.load()), eng.uiKeyNotes.load());
        }
        else std::printf("key: %s %s\n", kNoteNames[r], scaleName(sc));
        if (a.chords) std::printf("chords: %zu chord notes on channel %d\n", chordCh != ns.channel ? notes[kChordSrc].size() : v.size(), chordCh);
    }
    if (a.trig) {
        int perSlot[kMaxTriggerSlots] = {};
        int other = 0;
        for (const auto& n : notes[kTrigSrc]) {
            bool found = false;
            for (int s = 0; s < kMaxTriggerSlots && !found; ++s)
                if (eng.triggers.examplesIn(s) > 0 && eng.triggers.slots[s].note == n.note) { ++perSlot[s]; found = true; }
            if (!found) ++other;
        }
        std::printf("triggers: %zu hits", notes[kTrigSrc].size());
        if (eng.triggers.settings.ignoreSung) std::printf(" (%d onsets ignored as sung syllables)", eng.triggers.sungSuppressed());
        std::printf("\n");
        for (int s = 0; s < kMaxTriggerSlots; ++s)
            if (eng.triggers.examplesIn(s) > 0)
                std::printf("  slot %d %-12s note %3d: %d\n", s, eng.triggers.slots[s].name.c_str(), eng.triggers.slots[s].note, perSlot[s]);
        if (other) std::printf("  (other notes: %d)\n", other);
    }
    if (a.expr) {
        std::printf("expression CCs:");
        for (const auto& [cc, n] : ccCount) std::printf(" CC%d x%d", cc, n);
        std::printf("\n");
    }
    if (a.events) {
        std::printf("\nnotes (time s, note, velocity, length ms, channel):\n");
        for (int s = 0; s < kNumSrc; ++s)
            for (const auto& n : notes[s])
                std::printf("  %8.3f  %-4s %3d  vel %3d  %6.0f ms  ch %d\n", n.on, noteName(n.note).c_str(), n.note, n.vel,
                            1000.0 * (n.off >= 0 ? n.off - n.on : 0), n.ch);
    }
    std::printf("wrote %s\n", a.out.c_str());
    return 0;
}
