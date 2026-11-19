#include "vox/Engine.h"
#include <algorithm>
#include <cmath>

namespace vox {

void Engine::prepare(double sampleRate, int maxBlockSize) {
    sr = sampleRate;
    buf.assign(size_t(std::max(1, maxBlockSize)), 0.0f);
    est.reserve(256);
    pitch.prepare(sampleRate, maxBlockSize);
    notes.prepare(sampleRate);
    triggers.prepare(sampleRate, maxBlockSize);
    expression.prepare(sampleRate, maxBlockSize);
    reset();
}

void Engine::reset() {
    pitch.reset(); notes.reset(); triggers.reset(); expression.reset(); keyDetect.reset();
}

int Engine::latencySamples() const {
    int l = 0;
    if (pitchOn) l = std::max(l, pitch.latencySamples());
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
        est.clear();
        pitch.process(buf.data(), n, est);
        if (autoKey) {
            int r; bool minor; float c;
            keyDetect.best(r, minor, c);
            if (c > 0.6f) { notes.settings.root = r; notes.settings.scale = minor ? Scale::NaturalMinor : Scale::Major; }
        }
        const int before = notes.currentNote();
        notes.process(est, out);
        const int after = notes.currentNote();
        if (after >= 0 && after != before) keyDetect.addNote(after, 0.25f);
        uiNote.store(after);
        uiPitch.store(notes.currentPitch());
    }
    if (triggersOn) triggers.process(buf.data(), n, out);
    if (expressionOn) expression.process(buf.data(), n, out);

    std::stable_sort(out.begin() + long(start), out.end(),
                     [](const MidiEvent& a, const MidiEvent& b) { return a.sampleOffset < b.sampleOffset; });
}

} // namespace vox
