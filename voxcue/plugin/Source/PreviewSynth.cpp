#include "PreviewSynth.h"

#include <cmath>

namespace voxcue {

namespace {
constexpr double kTwoPi = 6.283185307179586;

float polyBlep(double t, double dt) {
    if (t < dt) {
        t /= dt;
        return float(t + t - t * t - 1.0);
    }
    if (t > 1.0 - dt) {
        t = (t - 1.0) / dt;
        return float(t * t + t + t + 1.0);
    }
    return 0.0f;
}
} // namespace

void PreviewSynth::prepare(double sampleRate) {
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    reset();
}

void PreviewSynth::reset() {
    for (auto& v : voices) v = Voice{};
    bend.fill(0.0f);
}

int PreviewSynth::activeVoices() const {
    int n = 0;
    for (const auto& v : voices) n += v.kind != Kind::Off ? 1 : 0;
    return n;
}

float PreviewSynth::noise() {
    rng = rng * 1664525u + 1013904223u;
    return float(int32_t(rng)) * (1.0f / 2147483648.0f);
}

void PreviewSynth::noteOn(int ch, int note, float velocity) {
    Kind kind = Kind::Tone;
    if (ch == trigChannel) {
        switch (note) {
            case 35: case 36: kind = Kind::Kick; break;
            case 38: case 40: kind = Kind::Snare; break;
            case 42: case 44: kind = Kind::Hat; break;
            case 46: kind = Kind::OpenHat; break;
            case 39: kind = Kind::Clap; break;
            default: kind = Kind::Click; break;
        }
        if (kind == Kind::Hat)   // closed hat chokes the open hat
            for (auto& v : voices)
                if (v.kind == Kind::OpenHat && v.channel == ch) v.kind = Kind::Hat;
    }

    Voice* target = nullptr;
    for (auto& v : voices)   // re-use the voice already playing this note
        if (v.kind != Kind::Off && v.channel == ch && v.note == note) { target = &v; break; }
    if (target == nullptr)
        for (auto& v : voices)
            if (v.kind == Kind::Off) { target = &v; break; }
    if (target == nullptr) {   // steal: oldest released voice, else oldest voice
        for (int pass = 0; pass < 2 && target == nullptr; ++pass)
            for (auto& v : voices)
                if ((pass == 1 || !v.held) && (target == nullptr || v.order < target->order)) target = &v;
    }

    auto& v = *target;
    const bool legato = v.kind == Kind::Tone && kind == Kind::Tone;
    const float keepEnv = legato ? v.env : 0.0f;
    const double keepPhase = legato ? v.phase : 0.0;
    v = Voice{};
    v.kind = kind;
    v.note = note;
    v.channel = ch;
    v.gain = 0.2f + 0.8f * juce::jlimit(0.0f, 1.0f, velocity);
    v.env = keepEnv;
    v.phase = keepPhase;
    v.held = kind == Kind::Tone;
    v.order = ++counter;
}

void PreviewSynth::noteOff(int ch, int note) {
    for (auto& v : voices)
        if (v.kind == Kind::Tone && v.held && v.channel == ch && v.note == note) {
            v.held = false;
            v.stage = 2;
        }
}

void PreviewSynth::handle(const juce::MidiMessage& m) {
    const int ch = m.getChannel();
    if (ch < 1 || ch > 16) return;
    if (m.isNoteOn()) {
        noteOn(ch, m.getNoteNumber(), m.getFloatVelocity());
    } else if (m.isNoteOff()) {
        noteOff(ch, m.getNoteNumber());
    } else if (m.isPitchWheel()) {
        bend[size_t(ch - 1)] = juce::jlimit(-1.0f, 1.0f, float(m.getPitchWheelValue() - 8192) / 8192.0f);
    } else if (m.isAllNotesOff() || m.isAllSoundOff()) {
        const bool hard = m.isAllSoundOff();
        for (auto& v : voices) {
            if (v.channel != ch || v.kind == Kind::Off) continue;
            if (hard) v.kind = Kind::Off;
            else if (v.kind == Kind::Tone) { v.held = false; v.stage = 2; }
        }
    } else if (m.isResetAllControllers()) {
        bend[size_t(ch - 1)] = 0.0f;
    }
}

float PreviewSynth::renderTone(Voice& v) {
    const float pitch = float(v.note) + bend[size_t((v.channel - 1) & 15)] * bendRange;
    const double freq = 440.0 * std::exp2((double(pitch) - 69.0) / 12.0);
    const double dt = juce::jlimit(1.0e-6, 0.45, freq / sr);

    const double t = v.phase;
    const float saw = float(2.0 * t - 1.0) - polyBlep(t, dt);
    const float tri = float(2.0 * std::abs(2.0 * t - 1.0) - 1.0);
    v.phase += dt;
    if (v.phase >= 1.0) v.phase -= 1.0;
    const float raw = 0.4f * saw + 0.6f * tri;

    // gentle 2-pole low-pass, brighter with velocity
    const float fc = 1400.0f + 2600.0f * v.gain;
    const float a = 1.0f - std::exp(float(-kTwoPi) * fc / float(sr));
    v.lp += a * (raw - v.lp);
    v.lp2 += a * (v.lp - v.lp2);

    // ADSR: 6 ms attack, 250 ms decay to 0.65, 120 ms release
    switch (v.stage) {
        case 0:
            v.env += float(1.0 / (0.006 * sr));
            if (v.env >= 1.0f) { v.env = 1.0f; v.stage = 1; }
            break;
        case 1:
            v.env += (0.65f - v.env) * float(1.0 - std::exp(-1.0 / (0.25 * sr)));
            break;
        default:
            v.env *= float(std::exp(-1.0 / (0.12 * sr)));
            if (v.env < 1.0e-4f) v.kind = Kind::Off;
            break;
    }
    return v.lp2 * v.env * v.gain * 0.3f;
}

float PreviewSynth::renderDrum(Voice& v) {
    const double t = double(v.age) / sr;
    const float tf = float(t);
    float s = 0.0f;
    double maxLen = 0.5;

    auto highpass = [&v](float x, float coeff) {   // first-order high-pass
        v.hpOut = coeff * (v.hpOut + x - v.hpPrev);
        v.hpPrev = x;
        return v.hpOut;
    };

    switch (v.kind) {
        case Kind::Kick: {
            const double f = 48.0 + 110.0 * std::exp(-t / 0.035);
            v.phase += f / sr;
            s = float(std::sin(kTwoPi * v.phase)) * std::exp(-tf / 0.32f) + 0.3f * noise() * std::exp(-tf / 0.002f);
            maxLen = 1.2;
            break;
        }
        case Kind::Snare: {
            const float tone = float(std::sin(kTwoPi * 185.0 * t)) * std::exp(-tf / 0.07f) * 0.5f;
            s = tone + 0.8f * highpass(noise(), 0.7f) * std::exp(-tf / 0.13f);
            maxLen = 0.6;
            break;
        }
        case Kind::Hat:
        case Kind::OpenHat: {
            const float decay = v.kind == Kind::Hat ? 0.035f : 0.28f;
            s = 0.7f * highpass(noise(), 0.35f) * std::exp(-tf / decay);
            maxLen = v.kind == Kind::Hat ? 0.3 : 1.2;
            break;
        }
        case Kind::Clap: {
            float env = 0.0f;
            for (int b = 0; b < 3; ++b) {
                const float tb = tf - 0.011f * float(b);
                if (tb >= 0.0f) env += std::exp(-tb / 0.006f);
            }
            if (tf > 0.03f) env += 0.8f * std::exp(-(tf - 0.03f) / 0.11f);
            const float bp = highpass(noise(), 0.6f);
            v.lp += 0.45f * (bp - v.lp);
            s = 0.9f * v.lp * env;
            maxLen = 0.6;
            break;
        }
        case Kind::Click:
            s = 0.6f * noise() * std::exp(-tf / 0.0025f) + 0.5f * float(std::sin(kTwoPi * 1500.0 * t)) * std::exp(-tf / 0.012f);
            maxLen = 0.1;
            break;
        case Kind::Off:
        case Kind::Tone:
            break;
    }
    if (t > maxLen) v.kind = Kind::Off;
    return s * v.gain * 0.6f;
}

void PreviewSynth::renderVoices(float* out, int start, int end) {
    for (int i = start; i < end; ++i) {
        float mix = 0.0f;
        for (auto& v : voices) {
            if (v.kind == Kind::Off) continue;
            mix += v.kind == Kind::Tone ? renderTone(v) : renderDrum(v);
            ++v.age;
        }
        out[i] += std::tanh(mix);
    }
}

void PreviewSynth::render(const juce::MidiBuffer& midi, float* out, int numSamples) {
    int pos = 0;
    for (const auto meta : midi) {
        const int at = juce::jlimit(0, numSamples, meta.samplePosition);
        if (at > pos) {
            renderVoices(out, pos, at);
            pos = at;
        }
        handle(meta.getMessage());
    }
    if (pos < numSamples) renderVoices(out, pos, numSamples);
}

} // namespace voxcue
