#include "MidiCapture.h"

#include <algorithm>
#include <cmath>

namespace voxcue::capture {

//==============================================================================
// EventFifo
EventFifo::EventFifo(int capacity) : fifo(capacity), buffer(size_t(capacity)) {}

bool EventFifo::push(const Event& e) {
    const auto scope = fifo.write(1);
    if (scope.blockSize1 + scope.blockSize2 < 1) {
        droppedCount.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    buffer[size_t(scope.blockSize1 > 0 ? scope.startIndex1 : scope.startIndex2)] = e;
    return true;
}

int EventFifo::pop(Event* dest, int maxEvents) {
    const auto scope = fifo.read(maxEvents);
    int n = 0;
    for (int i = 0; i < scope.blockSize1; ++i) dest[n++] = buffer[size_t(scope.startIndex1 + i)];
    for (int i = 0; i < scope.blockSize2; ++i) dest[n++] = buffer[size_t(scope.startIndex2 + i)];
    return n;
}

void EventFifo::reset() {
    fifo.reset();
    droppedCount.store(0);
}

//==============================================================================
// Keys
namespace {

const char* const kPitchNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

// Krumhansl-Kessler key profiles (public-domain music-psychology data).
constexpr double kMajor[12] = {6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88};
constexpr double kMinor[12] = {6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17};

bool isPercussion(const Note& n, uint16_t mask) { return ((mask >> ((n.channel - 1) & 15)) & 1u) != 0; }

double pearson(const double* x, const double* y) {
    double mx = 0, my = 0;
    for (int i = 0; i < 12; ++i) { mx += x[i]; my += y[i]; }
    mx /= 12.0; my /= 12.0;
    double sxy = 0, sxx = 0, syy = 0;
    for (int i = 0; i < 12; ++i) {
        const double dx = x[i] - mx, dy = y[i] - my;
        sxy += dx * dy; sxx += dx * dx; syy += dy * dy;
    }
    if (sxx <= 0.0 || syy <= 0.0) return 0.0;
    return sxy / std::sqrt(sxx * syy);
}

void sortNotes(std::vector<Note>& v) {
    std::stable_sort(v.begin(), v.end(), [](const Note& a, const Note& b) {
        if (a.start < b.start) return true;
        if (b.start < a.start) return false;
        return a.note < b.note;
    });
}

// Joins same-channel same-pitch notes that overlap or are separated by less than `gap` seconds.
std::vector<Note> mergeSamePitch(const std::vector<Note>& in, double gap) {
    std::vector<Note> out;
    out.reserve(in.size());
    for (const auto& n : in) {
        Note* prev = nullptr;
        for (auto it = out.rbegin(); it != out.rend(); ++it)
            if (it->channel == n.channel && it->note == n.note) { prev = &*it; break; }
        if (prev != nullptr && n.start - prev->end < gap) {
            prev->end = std::max(prev->end, n.end);
            prev->velocity = std::max(prev->velocity, n.velocity);
            continue;
        }
        out.push_back(n);
    }
    return out;
}

// Removes short passing notes sung while sliding between two longer notes a step or two apart.
void removeTransitional(std::vector<Note>& chan, double maxLen) {
    constexpr double kTouch = 0.030, kOverlap = 0.005;
    for (size_t i = 1; i + 1 < chan.size();) {
        Note& a = chan[i - 1];
        const Note& b = chan[i];
        const Note& c = chan[i + 1];
        const double lb = b.length();
        const int dab = std::abs(b.note - a.note), dbc = std::abs(c.note - b.note);
        const double gab = b.start - a.end, gbc = c.start - b.end;
        const bool isPassing = lb < maxLen && a.length() >= 2.0 * lb && c.length() >= 2.0 * lb
                               && gab > -kOverlap && gab < kTouch && gbc > -kOverlap && gbc < kTouch
                               && dab >= 1 && dab <= 2 && dbc >= 1 && dbc <= 2;
        if (isPassing) {
            a.end = std::max(a.end, c.start);   // the previous note holds until the target note
            chan.erase(chan.begin() + std::ptrdiff_t(i));
        } else {
            ++i;
        }
    }
}

} // namespace

juce::String keyName(int root, bool minor, bool shortForm) {
    if (root < 0 || root > 11) return "-";
    return juce::String(kPitchNames[root]) + (shortForm ? (minor ? " min" : " maj") : (minor ? " minor" : " major"));
}

juce::String KeyGuess::name() const { return keyName(root, minor, false); }
juce::String KeyGuess::shortName() const { return keyName(root, minor, true); }

KeyGuess suggestKey(const std::vector<Note>& notes, uint16_t excludeChannels) {
    double hist[12] = {};
    double total = 0.0;
    for (const auto& n : notes) {
        if (isPercussion(n, excludeChannels)) continue;
        const double w = std::max(0.0, n.length());
        hist[((n.note % 12) + 12) % 12] += w;
        total += w;
    }
    KeyGuess best;
    if (total <= 0.0) return best;
    double bestScore = -2.0;
    for (int r = 0; r < 12; ++r) {
        double maj[12], min[12];
        for (int pc = 0; pc < 12; ++pc) {
            maj[pc] = kMajor[(pc - r + 12) % 12];
            min[pc] = kMinor[(pc - r + 12) % 12];
        }
        const double sMaj = pearson(hist, maj), sMin = pearson(hist, min);
        if (sMaj > bestScore) { bestScore = sMaj; best.root = r; best.minor = false; }
        if (sMin > bestScore) { bestScore = sMin; best.root = r; best.minor = true; }
    }
    best.score = float(bestScore);
    return best;
}

int transposeToRoot(const KeyGuess& from, int toRoot) {
    if (!from.valid()) return 0;
    int d = ((toRoot - from.root) % 12 + 12) % 12;
    if (d > 5) d -= 12;
    return d;
}

//==============================================================================
// Clean-up / quantise
std::vector<Note> cleanNotes(std::vector<Note> notes, const CleanOptions& opt) {
    sortNotes(notes);
    const double gap = std::max(0.0, opt.mergeGapMs) / 1000.0;
    const double minLen = std::max(0.0, opt.minNoteMs) / 1000.0;
    const double maxPassing = std::max(0.0, opt.transitionalMaxMs) / 1000.0;

    std::vector<Note> perc, mel;
    for (const auto& n : notes) (isPercussion(n, opt.percussionChannels) ? perc : mel).push_back(n);

    // Triggers: only remove double hits of the same pad (no minimum length: trigger notes are fixed-length).
    std::vector<Note> outPerc;
    const double dupWindow = std::max(gap, 0.030);
    for (const auto& n : perc) {
        Note* prev = nullptr;
        for (auto it = outPerc.rbegin(); it != outPerc.rend(); ++it)
            if (it->channel == n.channel && it->note == n.note) { prev = &*it; break; }
        if (prev != nullptr && n.start - prev->start < dupWindow) {
            prev->end = std::max(prev->end, n.end);
            prev->velocity = std::max(prev->velocity, n.velocity);
            continue;
        }
        outPerc.push_back(n);
    }

    // Melodic: merge fragments -> drop passing notes -> drop ghost notes -> merge again.
    mel = mergeSamePitch(mel, gap);
    std::vector<Note> outMel;
    for (int ch = 1; ch <= 16; ++ch) {
        std::vector<Note> chan;
        for (const auto& n : mel) if (n.channel == ch) chan.push_back(n);
        if (chan.empty()) continue;
        removeTransitional(chan, maxPassing);
        for (const auto& n : chan) if (n.length() >= minLen) outMel.push_back(n);
    }
    sortNotes(outMel);
    outMel = mergeSamePitch(outMel, gap);

    outMel.insert(outMel.end(), outPerc.begin(), outPerc.end());
    sortNotes(outMel);
    return outMel;
}

std::vector<Note> quantiseNotes(std::vector<Note> notes, double bpm, int stepsPerBeat) {
    if (bpm <= 0.0 || stepsPerBeat <= 0) return notes;
    const double grid = 60.0 / bpm / double(stepsPerBeat);
    for (auto& n : notes) {
        const double s = std::round(n.start / grid) * grid;
        double e = std::round(n.end / grid) * grid;
        if (e <= s) e = s + grid;
        n.start = s;
        n.end = e;
    }
    // Two hits of the same note snapped onto the same step: keep one.
    sortNotes(notes);
    std::vector<Note> out;
    for (const auto& n : notes) {
        bool dup = false;
        for (const auto& o : out)
            dup = dup || (o.channel == n.channel && o.note == n.note && std::abs(o.start - n.start) < grid * 0.5);
        if (!dup) out.push_back(n);
    }
    // Same-pitch notes must not overlap after snapping.
    for (size_t i = 0; i < out.size(); ++i)
        for (size_t j = i + 1; j < out.size(); ++j)
            if (out[j].channel == out[i].channel && out[j].note == out[i].note && out[j].start < out[i].end) {
                out[i].end = out[j].start;
                break;
            }
    return out;
}

RenderedTake renderTake(const Take& take) {
    RenderedTake r;
    r.bpm = take.bpm > 0.0 ? take.bpm : 120.0;
    r.notes = take.source();
    r.controls = take.controls;

    if (take.transpose != 0)
        for (auto& n : r.notes)
            if (!isPercussion(n, take.percussionChannels)) n.note = juce::jlimit(0, 127, n.note + take.transpose);

    // Bar alignment: when the host was running, put the clip start on the bar line before the take
    // (4/4 assumed) so a clip dropped on a bar keeps the original groove.
    if (take.hasPpq) {
        const double beatsIntoBar = take.startPpq - std::floor(take.startPpq / 4.0) * 4.0;
        r.leadInSec = juce::jlimit(0.0, 4.0, beatsIntoBar) * 60.0 / r.bpm;
    }
    for (auto& n : r.notes) { n.start += r.leadInSec; n.end += r.leadInSec; }
    for (auto& c : r.controls) c.time += r.leadInSec;

    if (take.quantise) r.notes = quantiseNotes(std::move(r.notes), r.bpm, 4);

    double end = r.leadInSec + take.lengthSec;
    for (const auto& n : r.notes) end = std::max(end, n.end);
    const double beat = 60.0 / r.bpm;
    r.lengthSec = std::ceil(end / beat - 1e-6) * beat;   // round the clip up to whole beats
    return r;
}

//==============================================================================
// MIDI file export
juce::MidiFile makeMidiFile(const Take& take, int ppq) {
    const auto r = renderTake(take);
    const double ticksPerSec = r.bpm / 60.0 * double(ppq);
    auto ticks = [ticksPerSec](double sec) { return std::round(std::max(0.0, sec) * ticksPerSec); };
    const double endTick = ticks(r.lengthSec);

    juce::MidiFile mf;
    mf.setTicksPerQuarterNote(ppq);

    juce::MidiMessageSequence meta;
    meta.addEvent(juce::MidiMessage::textMetaEvent(3, "VoxCue Take " + juce::String(take.id)), 0.0);
    meta.addEvent(juce::MidiMessage::tempoMetaEvent(juce::roundToInt(60000000.0 / r.bpm)), 0.0);
    meta.addEvent(juce::MidiMessage::timeSignatureMetaEvent(4, 4), 0.0);
    if (take.key.valid()) {
        // key signature: sharps/flats count from the circle of fifths (relative major for minor keys)
        const int majorRoot = take.key.minor ? (take.key.root + 3) % 12 : take.key.root;
        static constexpr int kFifths[12] = {0, -5, 2, -3, 4, -1, 6, 1, -4, 3, -2, 5};
        meta.addEvent(juce::MidiMessage::keySignatureMetaEvent(kFifths[majorRoot], take.key.minor), 0.0);
    }
    meta.addEvent(juce::MidiMessage::endOfTrack(), endTick);
    mf.addTrack(meta);

    uint32_t used = 0;
    for (const auto& n : r.notes) used |= 1u << ((n.channel - 1) & 15);
    for (int ch = 1; ch <= 16; ++ch) {
        if ((used & (1u << (ch - 1))) == 0) continue;
        const bool perc = ((take.percussionChannels >> (ch - 1)) & 1u) != 0;
        juce::MidiMessageSequence seq;
        seq.addEvent(juce::MidiMessage::textMetaEvent(3, juce::String(perc ? "VoxCue Triggers" : "VoxCue Notes")
                                                             + " (ch " + juce::String(ch) + ")"),
                     0.0);
        for (const auto& n : r.notes) {
            if (n.channel != ch) continue;
            const auto vel = juce::uint8(juce::jlimit(1, 127, n.velocity));
            seq.addEvent(juce::MidiMessage::noteOn(ch, n.note, vel), ticks(n.start));
            seq.addEvent(juce::MidiMessage::noteOff(ch, n.note), std::max(ticks(n.end), ticks(n.start) + 1.0));
        }
        if (!take.quantise)   // continuous controllers make no sense against snapped notes
            for (const auto& c : r.controls)
                if (((c.status & 0x0F) + 1) == ch)
                    seq.addEvent(juce::MidiMessage(c.status, c.data1, c.data2), ticks(c.time));
        seq.sort();
        seq.updateMatchedPairs();
        seq.addEvent(juce::MidiMessage::endOfTrack(), std::max(endTick, seq.getEndTime()));
        mf.addTrack(seq);
    }
    return mf;
}

bool writeMidiFile(const Take& take, const juce::File& file, int ppq) {
    if (!file.getParentDirectory().createDirectory()) return false;
    if (file.existsAsFile() && !file.deleteFile()) return false;
    juce::FileOutputStream os(file);
    if (os.failedToOpen()) return false;
    const auto mf = makeMidiFile(take, ppq);
    if (!mf.writeTo(os, 1)) return false;
    os.flush();
    return os.getStatus().wasOk();
}

juce::String suggestedFileName(const Take& take) {
    juce::String s = "VoxCue Take " + juce::String(take.id);
    if (take.key.valid()) {
        int root = take.key.root;
        if (take.transpose != 0) root = ((root + take.transpose) % 12 + 12) % 12;
        s << " - " << keyName(root, take.key.minor, true).replace("#", "sharp");
    }
    s << " " << juce::String(juce::roundToInt(take.bpm)) << "bpm";
    if (!take.useCleaned) s << " raw";
    if (take.quantise) s << " q16";
    return juce::File::createLegalFileName(s + ".mid");
}

//==============================================================================
// MidiCapture
void MidiCapture::setSettings(const Settings& s) {
    auto differs = [](double a, double b) { return std::abs(a - b) > 1e-9; };
    const bool recleans = differs(s.clean.minNoteMs, settings.clean.minNoteMs)
                          || differs(s.clean.mergeGapMs, settings.clean.mergeGapMs)
                          || differs(s.clean.transitionalMaxMs, settings.clean.transitionalMaxMs);
    const bool disarm = settings.armed && !s.armed;
    settings = s;
    if (disarm && open) finishTake(lastActivity);
    if (recleans) {
        for (auto& t : history) {
            auto opt = settings.clean;
            opt.percussionChannels = t.percussionChannels;
            t.cleaned = cleanNotes(t.raw, opt);
            t.key = suggestKey(t.cleaned, t.percussionChannels);
        }
        ++changes;
    }
}

void MidiCapture::setSampleRate(double sr) {
    if (sr > 0.0) sampleRate = sr;
}

bool MidiCapture::wants(int ch) const {
    return (settings.capturePitch && ch == settings.pitchChannel)
           || (settings.captureChords && ch == settings.chordChannel)
           || (settings.captureTriggers && ch == settings.triggerChannel);
}

void MidiCapture::startTake(juce::int64 at, const Event& e) {
    current = Take{};
    current.id = nextId++;
    current.started = juce::Time::getCurrentTime();
    current.sampleRate = sampleRate;
    current.bpmFromHost = e.bpm > 0.0;
    current.bpm = current.bpmFromHost ? e.bpm : 120.0;
    current.hasPpq = (e.flags & Event::hasPpq) != 0;
    current.startPpq = e.ppq;
    if (settings.triggerChannel != settings.pitchChannel && settings.triggerChannel != settings.chordChannel)
        current.percussionChannels = uint16_t(1u << ((settings.triggerChannel - 1) & 15));
    current.keyRootAtCapture = settings.userRoot;
    current.keyMinorAtCapture = settings.userMinor;
    takeStart = lastActivity = at;
    held.clear();
    open = true;
    ++changes;
}

void MidiCapture::closeHeld(int channel, juce::int64 at) {
    for (auto it = held.begin(); it != held.end();) {
        if (channel == 0 || it->channel == channel) {
            current.raw[it->index].end = std::max(current.raw[it->index].start, secs(at));
            it = held.erase(it);
        } else {
            ++it;
        }
    }
}

void MidiCapture::finishTake(juce::int64 at) {
    if (!open) return;
    closeHeld(0, at);
    open = false;
    ++changes;
    if (current.raw.empty()) return;
    double len = secs(at);
    for (const auto& n : current.raw) len = std::max(len, n.end);
    current.lengthSec = len;
    auto opt = settings.clean;
    opt.percussionChannels = current.percussionChannels;
    current.cleaned = cleanNotes(current.raw, opt);
    current.key = suggestKey(current.cleaned, current.percussionChannels);
    if (!current.key.valid()) current.key = suggestKey(current.raw, current.percussionChannels);
    history.push_front(std::move(current));
    while (int(history.size()) > kMaxTakes) history.pop_back();
}

void MidiCapture::handle(const Event& e) {
    if ((e.flags & Event::transport) != 0) {
        const juce::int64 at = e.samplePos;
        if ((e.flags & Event::hostPlaying) != 0) {
            // Host started: a new take begins at the play position (bar-aligned clip).
            if (open) finishTake(lastActivity);
            if (settings.armed) {
                startTake(at, e);
                startedByHost = true;
            }
        } else if (open) {
            finishTake(std::max(lastActivity, at));
        }
        return;
    }
    if (!settings.armed) return;

    const int type = e.status & 0xF0;
    const int ch = (e.status & 0x0F) + 1;
    if (!wants(ch)) return;

    // Latency compensation: when the voice really happened.
    const int lat = std::max(0, ch == settings.triggerChannel ? settings.triggerLatencySamples
                                                               : settings.pitchLatencySamples);
    juce::int64 at = e.samplePos - lat;
    if (open) at = std::max(at, takeStart);

    if (type == 0x90 && e.data2 > 0) {
        if (!open) {
            Event shifted = e;
            if (e.bpm > 0.0 && sampleRate > 0.0) shifted.ppq -= double(lat) / sampleRate * e.bpm / 60.0;
            startTake(at, shifted);
            startedByHost = false;
        }
        closeHeldNote(ch, e.data1, at);   // re-trigger of a held note
        Note n;
        n.start = n.end = secs(at);
        n.note = e.data1;
        n.velocity = e.data2;
        n.channel = ch;
        current.raw.push_back(n);
        held.push_back({ch, int(e.data1), current.raw.size() - 1});
        lastActivity = std::max(lastActivity, at);
        ++changes;
    } else if (type == 0x80 || type == 0x90) {
        if (!open) return;
        closeHeldNote(ch, e.data1, at);
        lastActivity = std::max(lastActivity, at);
    } else if (type == 0xB0 && (e.data1 == 120 || e.data1 == 123)) {
        if (open) {
            closeHeld(ch, at);
            lastActivity = std::max(lastActivity, at);
        }
    } else if (type == 0xB0 || type == 0xE0) {
        if (open) current.controls.push_back({secs(at), e.status, e.data1, e.data2});
    }
}

void MidiCapture::closeHeldNote(int channel, int note, juce::int64 at) {
    for (auto it = held.begin(); it != held.end(); ++it) {
        if (it->channel == channel && it->note == note) {
            current.raw[it->index].end = std::max(current.raw[it->index].start, secs(at));
            held.erase(it);
            return;
        }
    }
}

void MidiCapture::update(juce::int64 nowSample) {
    if (!open || !held.empty()) return;
    if (current.raw.empty() && startedByHost) return;   // waiting for the first note after Play
    const auto gap = juce::int64(std::max(0.1, settings.takeGapSec) * sampleRate);
    if (nowSample - lastActivity >= gap) finishTake(lastActivity);
}

double MidiCapture::liveLengthSec(juce::int64 nowSample) const {
    return open ? std::max(0.0, double(nowSample - takeStart) / sampleRate) : 0.0;
}

Take* MidiCapture::findTake(int id) {
    for (auto& t : history)
        if (t.id == id) return &t;
    return nullptr;
}

bool MidiCapture::removeTake(int id) {
    for (auto it = history.begin(); it != history.end(); ++it) {
        if (it->id == id) {
            history.erase(it);
            ++changes;
            return true;
        }
    }
    return false;
}

void MidiCapture::clear() {
    history.clear();
    ++changes;
}

juce::File MidiCapture::exportToTemp(const Take& take) {
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("VoxCue Clips");
    const auto file = dir.getChildFile(suggestedFileName(take));
    return writeMidiFile(take, file) ? file : juce::File();
}

} // namespace voxcue::capture
