#pragma once
#include <atomic>
#include <vector>

namespace vox {

// Mic / input calibration (F45, F48). Two timed steps measured on the raw (pre-gain) input:
//   NoiseFloor (2 s): the user stays quiet → noise floor level and spectral flatness.
//   Voice (4 s): the user sings / speaks at performance volume → typical voiced level (p50/p90) and peak.
// The result suggests an input gain and level thresholds; it does not touch any engine (the host applies them).
//
// Threading: prepare() allocates (call it off the audio thread). begin()/cancel() may be called from any thread
// (atomic hand-over); process() runs on the audio thread and is real-time safe; phase()/progress() are atomic reads;
// result() is valid once phase() == Done (it is written before Done is published and not touched until begin()).
enum class CalPhase { Idle, NoiseFloor, Voice, Done };

struct CalibrationResult {
    bool ok = false;
    const char* message = "Not calibrated yet.";   // static string, never freed

    // measured, raw input (dBFS)
    float noiseFloorDb = -120.0f;     // median 10 ms frame RMS during NoiseFloor
    float noiseFlatness = 0.0f;       // 0..1 spectral flatness of the noise (100 Hz..8 kHz); ~1 hiss, low = hum/tonal,
                                      // 0 for digital silence
    float voiceP50Db = -120.0f;       // median frame RMS of voiced frames (frames > noise + 6 dB)
    float voiceP90Db = -120.0f;       // 90th percentile frame RMS of voiced frames
    float voicePeakDb = -120.0f;      // sample peak during Voice
    int clippedSamples = 0;           // samples with |x| >= 0.99 during Voice
    float voicedFraction = 0.0f;      // share of Voice frames counted as voiced
    // Dynamic range of the performance (round 4): spread (p90 - p10, dB) of the peak levels of the separate
    // events (hits / sung note starts) found in the Voice step; eventCount = how many were found. 0 if < 4 events.
    float voiceDynamicRangeDb = 0.0f;
    int eventCount = 0;

    // suggestions. Gain brings voice p90 to about -12 dBFS (and the peak to at most -1 dBFS), clamped to +-24 dB.
    // All levels below are in dBFS AFTER that gain is applied (what the engines see).
    float suggestedInputGainDb = 0.0f;
    float suggestedPitchGateDb = -50.0f;     // NoteSettings::gateDb  (compared with window RMS)
    float suggestedTriggerGateDb = -45.0f;   // TriggerSettings::gateDb (compared with a 1.5 ms power envelope)
    float suggestedExprFloorDb = -60.0f;     // ExpressionSettings::floorDb (compared with a peak envelope)
    float suggestedExprCeilDb = -6.0f;       // ExpressionSettings::ceilDb
    // TriggerSettings::sensitivity for the measured dynamic range and noise (see Calibration.cpp). 0.5 (the
    // default) when fewer than 4 events were found.
    float suggestedTriggerSensitivity = 0.5f;
};

class Calibrator {
public:
    static constexpr float kNoiseSeconds = 2.0f;
    static constexpr float kVoiceSeconds = 4.0f;

    explicit Calibrator(double sampleRate = 48000.0);
    void prepare(double sampleRate);         // allocates; resets to Idle

    void begin();                            // (re)start at NoiseFloor
    void cancel();                           // back to Idle; the previous result is kept
    void process(const float* x, int n);     // mono input, any block size

    CalPhase phase() const;
    float progress() const;                  // 0..1 over both steps (1 when Done, 0 when Idle)
    float phaseProgress() const;             // 0..1 within the current step
    CalibrationResult result() const;

private:
    static constexpr int kBins = 600;        // -140 .. +10 dB, 0.25 dB bins
    void restart();
    void finishNoise();
    void finishVoice();
    void endFrame(bool noise);
    static void addHist(int* h, double db);
    static float percentile(const int* h, double p);

    double sr = 48000.0;
    int frameLen = 480, fftN = 1024, fftLog = 10;
    long noiseLen = 0, voiceLen = 0;
    std::vector<float> cosT, sinT, hann, fftBuf, re, im;
    std::vector<double> spec;
    std::vector<int> bitrev;

    std::atomic<int> cmd{0};                 // 0 none, 1 restart, 2 cancel
    std::atomic<int> ph{0};                  // CalPhase
    std::atomic<float> prog{0.f}, phProg{0.f};

    long pos = 0;                            // samples into current step
    int framePos = 0, fftPos = 0, specFrames = 0;
    double frameSum = 0, framePeak = 0;
    int noiseRms[kBins] = {}, noisePk[kBins] = {}, voiceRms[kBins] = {}, voicePk[kBins] = {}, eventPk[kBins] = {};
    double framePeakAc = 0, prevPkDb = -120.0, evMax = -120.0;   // event detection (DC-blocked frame peaks)
    int evFrames = 0, nEvents = 0;
    int voiceFrames = 0, voicedFrames = 0, clipped = 0;
    double peakAbs = 0;
    double dcR = 0.9987, dcX1 = 0, dcY1 = 0;   // DC blocker for the level/spectrum measurements
    bool dcInit = false;
    float noiseDb = -120.f, noiseFlat = 0.f;
    CalibrationResult res;
};

} // namespace vox
