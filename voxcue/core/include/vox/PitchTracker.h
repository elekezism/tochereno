#pragma once
#include <vector>

namespace vox {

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
    void setRange(float minHz, float maxHz);   // default 60..1200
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
