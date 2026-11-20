#include "vox/Engine.h"
#include <algorithm>
#include <cmath>

namespace vox {

void Engine::prepare(double sampleRate, int maxBlockSize) {
    sr = sampleRate;
    (void)scaleMask(Scale::Major, 0);   // build the static scale tables here, not on the audio thread
    buf.assign(size_t(std::max(1, maxBlockSize)), 0.0f);
    est.reserve(256);
    pitch.setVoiceRange(voiceRange);   // geometry only; prepare() allocates for the largest range
    appliedRange = voiceRange;
    notes.instrumentMode = voiceRange == VoiceRange::Instrument;
    pitch.prepare(sampleRate, maxBlockSize);
    notes.prepare(sampleRate);
    triggers.prepare(sampleRate, maxBlockSize);
    expression.prepare(sampleRate, maxBlockSize);
    reset();
}

void Engine::reset() {
    pitch.reset(); notes.reset(); triggers.reset(); expression.reset(); keyDetect.reset();
    keyIsLocked = false;
    uiKeyLocked.store(false);
}

void Engine::redetectKey() { redetectRequest.store(true); }

bool Engine::applyCollectedNotes() {
    const uint16_t m = collector.mask();
    collector.stop();
    if (!m) return false;
    notes.settings.scale = Scale::Custom;
    notes.settings.customMask = m;
    notes.settings.root = collector.suggestedRoot();
    return true;
}

float Engine::defaultStickiness(VoiceRange r) { return r == VoiceRange::Instrument ? kInstrumentStickiness : 0.5f; }

void Engine::applyVoiceRange() {
    if (voiceRange == appliedRange) return;
    pitch.setVoiceRange(voiceRange);
    notes.instrumentMode = voiceRange == VoiceRange::Instrument;
    appliedRange = voiceRange;
}

int Engine::latencySamples() const {
    int l = 0;
    if (pitchOn) l = std::max(l, voiceRange == appliedRange ? pitch.latencySamples() : PitchTracker::latencySamplesFor(voiceRange, sr));
    if (triggersOn) l = std::max(l, triggers.latencySamples());
    return l;
}

void Engine::allNotesOff(MidiOut& out, int off) {
    notes.allNotesOff(out, off);
    triggers.allNotesOff(out, off);
}

void Engine::process(const float* mono, int n, MidiOut& out) {
    if (n <= 0) return;
    if ((int)buf.size() < n) buf.resize(size_t(n));   // only if host exceeds maxBlockSize
    const float g = std::pow(10.0f, inputGainDb / 20.0f);
    double sum = 0;
    for (int i = 0; i < n; ++i) { buf[size_t(i)] = mono[i] * g; sum += double(buf[size_t(i)]) * buf[size_t(i)]; }
    uiLevelDb.store(float(10.0 * std::log10(sum / n + 1e-12)));

    const size_t start = out.size();
    if (pitchOn) {
        applyVoiceRange();
        est.clear();
        pitch.process(buf.data(), n, est);
        // Auto key state machine.
        if (redetectRequest.exchange(false) || (autoKey && !prevAutoKey)) { keyDetect.reset(); keyIsLocked = false; }
        prevAutoKey = autoKey;
        const bool listening = autoKey && !keyIsLocked;
        const bool collecting = collector.isActive();
        notes.forceChromatic = listening || collecting;

        const int before = notes.currentNote();
        notes.process(est, out);
        const int after = notes.currentNote();

        // Real sounding time: the note held at the end of the block is credited with the block's
        // duration (or the part after its onset if it started in this block).
        if (after >= 0) {
            float secs = float(n / sr);
            if (after != before) {
                int onOff = n;
                for (size_t i = start; i < out.size(); ++i)
                    if ((out[i].status & 0xF0) == 0x90 && out[i].data2 > 0) { onOff = std::min(onOff, out[i].sampleOffset); }
                secs = float(double(n - std::min(onOff, n - 1)) / sr);
            }
            if (listening) keyDetect.addNote(after, secs);
            if (collecting) collector.addNote(after, secs);
        }
        if (collecting) uiCollectedMask.store(collector.mask());

        if (listening) {
            int r; Scale sc; float c;
            keyDetect.bestScale(r, sc, c);
            const int distinct = keyDetect.distinctNotes();
            uiKeyRoot.store(r); uiKeyScale.store(int(sc)); uiKeyConfidence.store(c); uiKeyNotes.store(distinct);
            if (distinct >= autoKeyMinNotes && c >= autoKeyThreshold) {
                keyIsLocked = true;
                notes.settings.root = r;
                notes.settings.scale = sc;
            }
        }
        uiKeyLocked.store(autoKey && keyIsLocked);
        uiNote.store(after);
        uiPitch.store(notes.currentPitch());
    }
    // With pitch on, the trigger engine reuses this block's pitch estimates for TriggerSettings::ignoreSung.
    if (triggersOn) triggers.process(buf.data(), n, out, pitchOn ? &est : nullptr);
    if (expressionOn) expression.process(buf.data(), n, out);

    // Stable insertion sort by sampleOffset: allocation-free (std::stable_sort may allocate) and fast for
    // the few, mostly-ordered events produced per block.
    for (size_t i = start + 1; i < out.size(); ++i) {
        const MidiEvent ev = out[i];
        size_t j = i;
        while (j > start && out[j - 1].sampleOffset > ev.sampleOffset) { out[j] = out[j - 1]; --j; }
        out[j] = ev;
    }
}

} // namespace vox
