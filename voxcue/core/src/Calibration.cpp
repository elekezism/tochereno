// VoxCue input calibration (F45/F48).
//
// Measurement (raw input, before any input gain):
//   - 10 ms frames: RMS dB and sample-peak dB go into 0.25 dB histograms (fixed arrays, no allocation).
//   - NoiseFloor step (2 s): noiseFloorDb = median frame RMS; the frame-peak p95 is kept for the expression floor.
//     Non-overlapping Hann-windowed ~20 ms FFT frames are averaged into a power spectrum; noiseFlatness =
//     geometric / arithmetic mean of that spectrum over 100 Hz .. min(8 kHz, 0.45 fs).
//   - Voice step (4 s): frames whose RMS exceeds noise + 6 dB count as voiced; voiceP50/P90 = percentiles of their RMS,
//     voicePeakDb = sample peak, clippedSamples = |x| >= 0.99.
//
// Suggestions (g = suggestedInputGainDb, N/P50 = post-gain noise / voice p50, span = P50 - N):
//   g            = clamp(min(-12 - p90, -1 - peak), -24, +24)
//   pitch gate   = clamp(max(N + 0.4 span, P50 - 30), N + 6, P50 - 3)   (window RMS in NoteTracker)
//   trigger gate = clamp(max(N + 0.5 span, P50 - 24), N + 6, P50 - 3)   (fast power envelope; hits peak higher)
//   expr floor   = clamp(max(noise frame-peak p95 + g + 3, P50 - 36), N + 6, P50 - 6)  (peak envelope)
//   expr ceil    = clamp(voice frame-peak p90 + g, floor + 12, 0)
//   All suggestions are also kept within [-100, 0] dBFS.
//   trigger sensitivity (round 4): events = Voice-step frames whose (DC-blocked) peak is >= 15 dB above the noise
//   floor and >= 6 dB above the previous frame; an event's level is its peak over 4 frames (40 ms).
//   D = p90 - p10 of the event levels (voiceDynamicRangeDb, needs >= 4 events), M = p10 event level - noise floor
//   (how far the softest events clear the noise).
//     s = clamp(0.5 + (D - 10) / 30, 0.5, 1)           (<= 10 dB of spread keeps the default; 25 dB -> 1.0)
//     noise cap: s <= max(0.5, 0.5 + (M - 20) / 20)    (soft events < 20 dB over the noise: never above default)
//   The sensitivity suggestion never goes below the default 0.5: higher sensitivity lowers the onset ratio, so soft hits after
//   accents are caught, but in a noisy room it adds false triggers (realism: 8 false at 0.7 in the reverb+hum
//   scenario), hence the cap; lower sensitivity only lost hits in every realism scenario.
// Verdict (first match): clipping (>= 3 samples at |x| >= 0.99) → not ok; no voiced frames (< 10 % of the step) →
// not ok; too quiet (even +24 dB leaves p90 more than 6 dB under -12 dBFS) → not ok; too noisy (voice p50 within
// 12 dB of the noise floor) → not ok; otherwise ok.
#include "vox/Calibration.h"

#include <algorithm>
#include <cmath>

namespace vox {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kHistLo = -140.0, kHistStep = 0.25;
inline double toDb(double v) { return 10.0 * std::log10(v + 1e-30); }   // power → dB
}

Calibrator::Calibrator(double sampleRate) { prepare(sampleRate); }

void Calibrator::prepare(double sampleRate) {
    sr = sampleRate > 1000.0 ? sampleRate : 48000.0;
    frameLen = std::max(16, int(std::lround(0.010 * sr)));
    fftLog = 0;
    while ((1 << fftLog) < int(0.020 * sr)) ++fftLog;
    fftN = 1 << fftLog;
    noiseLen = long(std::lround(kNoiseSeconds * sr));
    voiceLen = long(std::lround(kVoiceSeconds * sr));
    cosT.resize(size_t(fftN / 2)); sinT.resize(size_t(fftN / 2));
    for (int i = 0; i < fftN / 2; ++i) { cosT[size_t(i)] = float(std::cos(2 * kPi * i / fftN)); sinT[size_t(i)] = float(-std::sin(2 * kPi * i / fftN)); }
    bitrev.resize(size_t(fftN));
    for (int i = 0; i < fftN; ++i) {
        int r = 0;
        for (int b = 0; b < fftLog; ++b) if (i & (1 << b)) r |= 1 << (fftLog - 1 - b);
        bitrev[size_t(i)] = r;
    }
    hann.resize(size_t(fftN));
    for (int i = 0; i < fftN; ++i) hann[size_t(i)] = float(0.5 - 0.5 * std::cos(2 * kPi * (i + 0.5) / fftN));
    fftBuf.assign(size_t(fftN), 0.f);
    re.assign(size_t(fftN), 0.f);
    im.assign(size_t(fftN), 0.f);
    spec.assign(size_t(fftN / 2 + 1), 0.0);
    cmd.store(0);
    ph.store(int(CalPhase::Idle));
    prog.store(0.f); phProg.store(0.f);
    res = CalibrationResult{};
}

void Calibrator::begin() {
    cmd.store(1);
    ph.store(int(CalPhase::NoiseFloor));
    prog.store(0.f); phProg.store(0.f);
}

void Calibrator::cancel() {
    cmd.store(2);
    ph.store(int(CalPhase::Idle));
    prog.store(0.f); phProg.store(0.f);
}

CalPhase Calibrator::phase() const { return CalPhase(ph.load()); }
float Calibrator::progress() const { return prog.load(); }
float Calibrator::phaseProgress() const { return phProg.load(); }
CalibrationResult Calibrator::result() const { return res; }

void Calibrator::restart() {
    pos = 0; framePos = 0; fftPos = 0; specFrames = 0;
    frameSum = 0; framePeak = 0;
    std::fill(std::begin(noiseRms), std::end(noiseRms), 0);
    std::fill(std::begin(noisePk), std::end(noisePk), 0);
    std::fill(std::begin(voiceRms), std::end(voiceRms), 0);
    std::fill(std::begin(voicePk), std::end(voicePk), 0);
    std::fill(std::begin(eventPk), std::end(eventPk), 0);
    framePeakAc = 0; prevPkDb = -120.0; evMax = -120.0; evFrames = 0; nEvents = 0;
    std::fill(spec.begin(), spec.end(), 0.0);
    voiceFrames = voicedFrames = clipped = 0;
    peakAbs = 0;
    dcR = std::exp(-2.0 * 3.14159265358979323846 * 10.0 / sr);
    dcX1 = dcY1 = 0; dcInit = false;
    noiseDb = -120.f;
    noiseFlat = 0.f;
}

void Calibrator::addHist(int* h, double db) {
    const int b = int(std::floor((db - kHistLo) / kHistStep));
    ++h[std::min(kBins - 1, std::max(0, b))];
}

float Calibrator::percentile(const int* h, double p) {
    long total = 0;
    for (int b = 0; b < kBins; ++b) total += h[b];
    if (total == 0) return -120.f;
    const double target = p * double(total);
    long acc = 0;
    for (int b = 0; b < kBins; ++b) {
        acc += h[b];
        if (double(acc) >= target && h[b] > 0) return float(kHistLo + (b + 0.5) * kHistStep);
    }
    return float(kHistLo + (kBins - 0.5) * kHistStep);
}

void Calibrator::endFrame(bool noise) {
    const double rmsDb = std::max(-120.0, toDb(frameSum / frameLen));
    const double pkDb = std::max(-120.0, 20.0 * std::log10(framePeak + 1e-30));
    if (noise) {
        addHist(noiseRms, rmsDb); addHist(noisePk, pkDb);
    } else {
        ++voiceFrames;
        if (rmsDb > noiseDb + 6.0) { ++voicedFrames; addHist(voiceRms, rmsDb); addHist(voicePk, pkDb); }
        const double acDb = std::max(-120.0, 20.0 * std::log10(framePeakAc + 1e-30));
        if (evFrames > 0) {
            evMax = std::max(evMax, acDb);
            if (--evFrames == 0) { addHist(eventPk, evMax); ++nEvents; }
        } else if (acDb > noiseDb + 15.0 && acDb >= prevPkDb + 6.0) {
            evMax = acDb;
            evFrames = 3;
        }
        prevPkDb = acDb;
    }
    frameSum = 0; framePeak = 0; framePeakAc = 0; framePos = 0;
}

void Calibrator::finishNoise() {
    noiseDb = std::max(-120.f, percentile(noiseRms, 0.5));
    // spectral flatness of the averaged noise spectrum
    float flat = 0.f;
    if (specFrames > 0) {
        const int k0 = std::max(1, int(std::ceil(100.0 * fftN / sr)));
        const int k1 = std::min(fftN / 2, int(std::floor(std::min(8000.0, 0.45 * sr) * fftN / sr)));
        double lsum = 0, asum = 0; int cnt = 0;
        double tot = 0;
        for (int k = k0; k <= k1; ++k) tot += spec[size_t(k)];
        const double eps = 1e-12 * tot / std::max(1, k1 - k0 + 1) + 1e-40;
        for (int k = k0; k <= k1; ++k) { const double v = spec[size_t(k)] + eps; lsum += std::log(v); asum += v; ++cnt; }
        if (cnt > 0 && asum > 0 && tot > 1e-30) flat = float(std::min(1.0, std::exp(lsum / cnt) / (asum / cnt)));
    }
    noiseFlat = flat;
}

void Calibrator::finishVoice() {
    CalibrationResult r;
    r.noiseFloorDb = noiseDb;
    r.noiseFlatness = noiseFlat;
    r.voicedFraction = voiceFrames > 0 ? float(voicedFrames) / float(voiceFrames) : 0.f;
    r.voicePeakDb = float(std::max(-120.0, 20.0 * std::log10(peakAbs + 1e-30)));
    r.clippedSamples = clipped;
    const bool anyVoice = r.voicedFraction >= 0.10f;
    r.voiceP50Db = anyVoice ? percentile(voiceRms, 0.5) : noiseDb;
    r.voiceP90Db = anyVoice ? percentile(voiceRms, 0.9) : noiseDb;
    const float voicePk90 = anyVoice ? percentile(voicePk, 0.9) : r.voicePeakDb;
    const float noisePk95 = percentile(noisePk, 0.95);

    float g = std::min(-12.f - r.voiceP90Db, -1.f - r.voicePeakDb);
    g = std::min(24.f, std::max(-24.f, g));
    r.suggestedInputGainDb = g;
    const float N = noiseDb + g, P50 = r.voiceP50Db + g;
    const float span = P50 - N;
    auto clampTo = [](float v, float lo, float hi) { return std::min(std::max(v, lo), std::max(lo, hi)); };
    auto bound = [](float v) { return std::min(0.f, std::max(-100.f, v)); };
    // With a very quiet floor the noise-relative rules alone would give needlessly low thresholds (breaths and
    // mouth clicks pass, the expression range is mostly unused), so each also has a voice-relative minimum.
    r.suggestedPitchGateDb = bound(clampTo(std::max(N + 0.4f * span, P50 - 30.f), N + 6.f, P50 - 3.f));
    r.suggestedTriggerGateDb = bound(clampTo(std::max(N + 0.5f * span, P50 - 24.f), N + 6.f, P50 - 3.f));
    r.suggestedExprFloorDb = bound(clampTo(std::max(noisePk95 + g + 3.f, P50 - 36.f), N + 6.f, P50 - 6.f));
    r.suggestedExprCeilDb = bound(clampTo(voicePk90 + g, r.suggestedExprFloorDb + 12.f, 0.f));
    r.eventCount = nEvents;
    if (nEvents >= 4) {
        r.voiceDynamicRangeDb = percentile(eventPk, 0.9) - percentile(eventPk, 0.1);
        const float margin = percentile(eventPk, 0.1) - noiseDb;
        float sens = std::min(1.f, std::max(0.5f, 0.5f + (r.voiceDynamicRangeDb - 10.f) / 30.f));
        sens = std::min(sens, std::max(0.5f, 0.5f + (margin - 20.f) / 20.f));
        r.suggestedTriggerSensitivity = sens;
    }

    if (clipped >= 3) {
        r.ok = false;
        r.message = "Input is clipping. Lower the gain on your audio interface or mic, then calibrate again.";
    } else if (!anyVoice) {
        r.ok = false;
        r.message = "No voice detected. Sing or speak at performance volume during the voice step, then try again.";
    } else if (-12.f - r.voiceP90Db > 24.f + 6.f) {
        r.ok = false;
        r.message = "Input too quiet. Raise the gain on your audio interface or move closer to the mic.";
    } else if (r.voiceP50Db - noiseDb < 12.f) {
        r.ok = false;
        r.message = "Too noisy: background noise is within 12 dB of your voice. Reduce room noise, move closer, "
                    "or use a dynamic mic.";
    } else {
        r.ok = true;
        r.message = "Calibration OK.";
    }
    res = r;
}

void Calibrator::process(const float* x, int n) {
    const int c = cmd.exchange(0);
    if (c == 1) { restart(); ph.store(int(CalPhase::NoiseFloor)); }
    else if (c == 2) { ph.store(int(CalPhase::Idle)); return; }
    if (!x || n <= 0) return;
    CalPhase p = CalPhase(ph.load());
    if (p != CalPhase::NoiseFloor && p != CalPhase::Voice) return;

    for (int i = 0; i < n; ++i) {
        const double raw = std::isfinite(x[i]) ? double(x[i]) : 0.0;
        const double a = std::fabs(raw);   // peak / clipping: raw input (a DC offset does use up headroom)
        // Levels and the noise spectrum are measured after a DC blocker (10 Hz high-pass, seeded with the first sample): a DC
        // offset is not noise the gates have to clear (the engines remove it too).
        if (!dcInit) { dcX1 = raw; dcInit = true; }
        const double v = raw - dcX1 + dcR * dcY1;
        dcX1 = raw; dcY1 = std::fabs(v) < 1e-30 ? 0.0 : v;
        frameSum += v * v;
        framePeak = std::max(framePeak, a);
        framePeakAc = std::max(framePeakAc, std::fabs(v));
        if (p == CalPhase::NoiseFloor) {
            fftBuf[size_t(fftPos)] = float(v);
            if (++fftPos >= fftN) {
                fftPos = 0;
                for (int k = 0; k < fftN; ++k) { const int j = bitrev[size_t(k)]; re[size_t(j)] = fftBuf[size_t(k)] * hann[size_t(k)]; im[size_t(j)] = 0.f; }
                for (int len = 2; len <= fftN; len <<= 1) {
                    const int half = len >> 1, step = fftN / len;
                    for (int s = 0; s < fftN; s += len)
                        for (int k = 0; k < half; ++k) {
                            const float wr = cosT[size_t(k * step)], wi = sinT[size_t(k * step)];
                            const size_t ia = size_t(s + k), ib = ia + size_t(half);
                            const float tr = re[ib] * wr - im[ib] * wi, ti = re[ib] * wi + im[ib] * wr;
                            re[ib] = re[ia] - tr; im[ib] = im[ia] - ti; re[ia] += tr; im[ia] += ti;
                        }
                }
                for (int k = 0; k <= fftN / 2; ++k) spec[size_t(k)] += double(re[size_t(k)]) * re[size_t(k)] + double(im[size_t(k)]) * im[size_t(k)];
                ++specFrames;
            }
        } else {
            peakAbs = std::max(peakAbs, a);
            if (a >= 0.99) ++clipped;
        }
        if (++framePos >= frameLen) endFrame(p == CalPhase::NoiseFloor);
        ++pos;
        if (p == CalPhase::NoiseFloor && pos >= noiseLen) {
            if (framePos > frameLen / 2) endFrame(p == CalPhase::NoiseFloor);
            finishNoise();
            frameSum = 0; framePeak = 0; framePeakAc = 0; framePos = 0; pos = 0;
            p = CalPhase::Voice;
            ph.store(int(p));
        } else if (p == CalPhase::Voice && pos >= voiceLen) {
            if (framePos > frameLen / 2) endFrame(p == CalPhase::NoiseFloor);
            finishVoice();
            ph.store(int(CalPhase::Done));
            prog.store(1.f); phProg.store(1.f);
            return;
        }
    }
    const float stepProg = p == CalPhase::NoiseFloor ? float(pos) / float(noiseLen) : float(pos) / float(voiceLen);
    phProg.store(stepProg);
    const float total = kNoiseSeconds + kVoiceSeconds;
    prog.store(p == CalPhase::NoiseFloor ? stepProg * kNoiseSeconds / total : (kNoiseSeconds + stepProg * kVoiceSeconds) / total);
}

} // namespace vox
