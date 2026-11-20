#pragma once

// Built-in preview synth (spec F49): lets users audition VoxCue without routing MIDI to an instrument.
// 8 voices. Pitch/chord channels play a soft saw+triangle with ADSR and pitch-bend; the trigger channel
// plays tiny synthesised drums (36 kick, 38 snare, 42 closed hat, 46 open hat, 39 clap, else a click).
// Real-time safe: no allocation or locks after prepare().

#include <array>
#include <cstdint>
#include <juce_audio_basics/juce_audio_basics.h>

namespace voxcue {

class PreviewSynth {
public:
    static constexpr int kVoices = 8;

    void prepare(double sampleRate);
    void reset();                              // silence everything immediately
    void setTriggerChannel(int ch) { trigChannel = ch; }
    void setBendRange(int semis) { bendRange = float(juce::jlimit(1, 48, semis)); }

    // Consumes `midi` (sample-accurate) and ADDS numSamples of mono output to `out`.
    void render(const juce::MidiBuffer& midi, float* out, int numSamples);
    int activeVoices() const;

private:
    enum class Kind : uint8_t { Off, Tone, Kick, Snare, Hat, OpenHat, Clap, Click };
    struct Voice {
        Kind kind = Kind::Off;
        int note = 0, channel = 1;
        float gain = 0.0f;
        double phase = 0.0, phase2 = 0.0;
        float env = 0.0f;
        int stage = 0;          // tone: 0 attack, 1 decay/sustain, 2 release
        bool held = false;
        int64_t age = 0;        // samples since start
        uint64_t order = 0;     // start order for voice stealing
        float lp = 0.0f, lp2 = 0.0f, hpPrev = 0.0f, hpOut = 0.0f;
    };

    void handle(const juce::MidiMessage& m);
    void noteOn(int ch, int note, float velocity);
    void noteOff(int ch, int note);
    void renderVoices(float* out, int start, int end);
    float renderTone(Voice& v);
    float renderDrum(Voice& v);
    float noise();

    std::array<Voice, kVoices> voices{};
    std::array<float, 16> bend{};   // -1..+1 per channel
    double sr = 48000.0;
    float bendRange = 2.0f;
    int trigChannel = 10;
    uint64_t counter = 0;
    uint32_t rng = 0x12345678u;
};

} // namespace voxcue
