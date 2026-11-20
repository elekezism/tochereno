#pragma once
#include <vector>

namespace vox {

// Pitch range presets (F51 / F47). Each maps to a minHz..maxHz range; the analysis window (latencySamples) is
// ~2 / minHz, so higher ranges answer faster. See PitchTracker.cpp for the exact ranges and windows.
enum class VoiceRange { Full, Bass, Baritone, Tenor, Alto, Soprano, Instrument };
constexpr int kNumVoiceRanges = 7;
void voiceRangeHz(VoiceRange r, float& minHz, float& maxHz);
const char* voiceRangeName(VoiceRange r);

// Streaming monophonic pitch detector (YIN / pYIN-style). Pure C++, real-time safe after prepare().
class PitchTracker {
public:
    struct Estimate {
        int sampleOffset = 0;    // position in the current block where this hop ended
        float hz = 0.0f;         // 0 when unvoiced
        float confidence = 0.0f; // 0..1 (1 - aperiodicity)
        float rmsDb = -120.0f;   // level of the analysis window
    };

    void prepare(double sampleRate, int maxBlockSize);
    void reset();
    // Range changes never allocate (buffers are sized for the largest window in prepare()) and reset the analysis
    // state; call them before prepare() or between process() calls (same thread as process()).
    void setRange(float minHz, float maxHz);   // default 60..1200 (window capped at 2048 samples)
    void setVoiceRange(VoiceRange r);          // preset range; Instrument may use a window up to 4096 samples
    VoiceRange voiceRange() const;             // last preset set (Full after setRange with a custom range)
    // Window a preset would use at a sample rate (for UI / PDC display without touching the tracker).
    static int latencySamplesFor(VoiceRange r, double sampleRate);
    void setThreshold(float yinThreshold);     // default 0.15
    // Feed mono audio; appends one Estimate per hop (hop ~ 2.9 ms at 44.1k/48k).
    void process(const float* x, int n, std::vector<Estimate>& out);
    int latencySamples() const;                // analysis window delay

private:
    struct Impl; Impl* impl = nullptr;
public:
    PitchTracker(); ~PitchTracker();
    PitchTracker(const PitchTracker&) = delete; PitchTracker& operator=(const PitchTracker&) = delete;
};

} // namespace vox
