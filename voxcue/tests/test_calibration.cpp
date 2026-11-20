// Tests for vox::Calibrator (F45): noise floor / voice level measurement and suggested settings.
#include <cstring>
#include <string>

#include "TestUtil.h"
#include "vox/Calibration.h"

using namespace vox;

namespace {
constexpr double SR = 48000.0;

double rmsOf(const std::vector<float>& y) {
    double e = 0;
    for (float v : y) e += double(v) * v;
    return std::sqrt(e / std::max<size_t>(1, y.size()));
}

std::vector<float> noise(double seconds, double rmsDb, unsigned seed) {
    std::vector<float> y = testsig::silence(SR, seconds);
    testsig::addNoise(y, std::pow(10.0, rmsDb / 20.0), seed);
    return y;
}

// Phrases of a harmonic "voice" (0.5 s sung, 0.2 s pause) at the given RMS (of the sung parts), over a noise bed.
std::vector<float> voicePhrases(double seconds, double rmsDb, double noiseDb, unsigned seed) {
    std::vector<float> y;
    const double hz[] = {165, 196, 220, 247, 196, 147};
    int k = 0;
    while (double(y.size()) < seconds * SR) {
        std::vector<float> v = testsig::voice(SR, hz[k++ % 6], 0.5, 0.3, 20);
        const double g = std::pow(10.0, rmsDb / 20.0) / rmsOf(v);
        for (auto& s : v) s = float(s * g);
        const size_t fade = size_t(0.01 * SR);
        for (size_t i = 0; i < fade; ++i) { const float w = float(i) / fade; v[i] *= w; v[v.size() - 1 - i] *= w; }
        testsig::append(y, v);
        testsig::append(y, testsig::silence(SR, 0.2));
    }
    y.resize(size_t(seconds * SR));
    std::vector<float> n = noise(seconds, noiseDb, seed);
    for (size_t i = 0; i < y.size(); ++i) y[i] += n[i];
    return y;
}

CalibrationResult runCal(Calibrator& c, const std::vector<float>& quiet, const std::vector<float>& voice, int block) {
    c.begin();
    std::vector<float> all = quiet;
    testsig::append(all, voice);
    testsig::append(all, testsig::silence(SR, 0.5));   // extra audio after Done is ignored
    for (size_t p = 0; p < all.size(); p += size_t(block)) c.process(all.data() + p, int(std::min<size_t>(size_t(block), all.size() - p)));
    CHECK(c.phase() == CalPhase::Done);
    return c.result();
}

void print(const char* tag, const CalibrationResult& r) {
    std::printf("[%s] ok=%d \"%s\"\n   noise %.1f dB (flatness %.2f), voice p50 %.1f p90 %.1f peak %.1f dB, voiced %.0f%%, clipped %d\n"
                "   -> gain %+.1f dB, pitch gate %.1f, trigger gate %.1f, expr floor %.1f, expr ceil %.1f (post-gain dBFS)\n",
                tag, int(r.ok), r.message, r.noiseFloorDb, r.noiseFlatness, r.voiceP50Db, r.voiceP90Db, r.voicePeakDb,
                100.0 * r.voicedFraction, r.clippedSamples, r.suggestedInputGainDb, r.suggestedPitchGateDb,
                r.suggestedTriggerGateDb, r.suggestedExprFloorDb, r.suggestedExprCeilDb);
}

void checkOrdering(const CalibrationResult& r) {
    const float g = r.suggestedInputGainDb;
    const float N = r.noiseFloorDb + g, P50 = r.voiceP50Db + g;
    CHECK(r.suggestedPitchGateDb >= N + 6 - 1e-3 && r.suggestedPitchGateDb < P50);
    CHECK(r.suggestedTriggerGateDb >= N + 6 - 1e-3 && r.suggestedTriggerGateDb < P50);
    CHECK(r.suggestedExprFloorDb >= N + 6 - 1e-3 && r.suggestedExprFloorDb < P50);
    CHECK(r.suggestedExprCeilDb >= r.suggestedExprFloorDb + 12 - 1e-3 && r.suggestedExprCeilDb <= 0);
    CHECK(r.suggestedExprCeilDb > P50);
}
} // namespace

static void testTypical() {
    std::printf("-- typical: -60 dB noise, -20 dB voice\n");
    Calibrator c(SR);
    CHECK(c.phase() == CalPhase::Idle && c.progress() == 0.f && !c.result().ok);
    std::vector<float> q = noise(2.0, -60, 1), v = voicePhrases(4.0, -20, -60, 2);
    CalibrationResult r = runCal(c, q, v, 256);
    print("typical", r);
    CHECK(r.ok);
    CHECK(std::strstr(r.message, "OK") != nullptr);
    CHECK_NEAR(r.noiseFloorDb, -60, 1.5);
    CHECK_NEAR(r.voiceP50Db, -20, 2.0);
    CHECK_NEAR(r.suggestedInputGainDb, 8, 3);
    CHECK(r.noiseFlatness > 0.5f);              // white noise is spectrally flat
    CHECK(r.voicedFraction > 0.6f && r.voicedFraction < 0.8f);   // 0.5 s of every 0.7 s
    CHECK(r.clippedSamples == 0);
    checkOrdering(r);
    CHECK_NEAR(c.progress(), 1.0, 1e-6);

    // block-size independence
    for (int bs : {1, 64, 333, 4096}) {
        Calibrator c2(SR);
        CalibrationResult r2 = runCal(c2, q, v, bs);
        CHECK(r2.ok && r2.suggestedInputGainDb == r.suggestedInputGainDb && r2.suggestedPitchGateDb == r.suggestedPitchGateDb &&
              r2.noiseFloorDb == r.noiseFloorDb && r2.voiceP90Db == r.voiceP90Db);
    }
    // 44.1 kHz works the same (signals generated at 48 kHz, levels are what matter)
    Calibrator c3(44100.0);
    c3.begin();
    std::vector<float> all = q; testsig::append(all, v);
    c3.process(all.data(), int(all.size()));
    CHECK(c3.phase() == CalPhase::Done && c3.result().ok);
    CHECK_NEAR(c3.result().suggestedInputGainDb, r.suggestedInputGainDb, 1.0);
}

static void testPhases() {
    std::printf("-- phases / progress / cancel\n");
    Calibrator c(SR);
    c.begin();
    CHECK(c.phase() == CalPhase::NoiseFloor);
    std::vector<float> q = noise(1.0, -60, 3);
    c.process(q.data(), int(q.size()));
    CHECK(c.phase() == CalPhase::NoiseFloor);
    CHECK_NEAR(c.progress(), 1.0 / 6.0, 1e-3);
    CHECK_NEAR(c.phaseProgress(), 0.5, 1e-3);
    c.process(q.data(), int(q.size()));
    CHECK(c.phase() == CalPhase::Voice);
    std::vector<float> v = voicePhrases(2.0, -20, -60, 4);
    c.process(v.data(), int(v.size()));
    CHECK(c.phase() == CalPhase::Voice);
    CHECK_NEAR(c.progress(), 4.0 / 6.0, 1e-3);
    CHECK_NEAR(c.phaseProgress(), 0.5, 1e-3);
    c.cancel();
    CHECK(c.phase() == CalPhase::Idle && c.progress() == 0.f);
    c.process(v.data(), int(v.size()));
    CHECK(c.phase() == CalPhase::Idle);
    CHECK(!c.result().ok);   // nothing completed yet
    // restart from scratch after cancel
    std::vector<float> q2 = noise(2.0, -60, 5), v2 = voicePhrases(4.0, -20, -60, 6);
    CalibrationResult r = runCal(c, q2, v2, 512);
    CHECK(r.ok);
    // begin() while running restarts; result of a cancelled run keeps the previous result
    c.begin();
    c.process(q2.data(), 4800);
    c.cancel();
    c.process(q2.data(), 4800);
    CHECK(c.result().ok && c.result().suggestedInputGainDb == r.suggestedInputGainDb);
    // processing while idle / null input is harmless
    Calibrator idle(SR);
    idle.process(q2.data(), int(q2.size()));
    idle.process(nullptr, 100);
    CHECK(idle.phase() == CalPhase::Idle);
}

static void testTooNoisy() {
    std::printf("-- too noisy\n");
    Calibrator c(SR);
    CalibrationResult r = runCal(c, noise(2.0, -32, 7), voicePhrases(4.0, -24, -32, 8), 256);
    print("noisy", r);
    CHECK(!r.ok);
    CHECK(std::strstr(r.message, "noisy") != nullptr);
    CHECK(r.voiceP50Db - r.noiseFloorDb < 12);
}

static void testClipping() {
    std::printf("-- clipping\n");
    Calibrator c(SR);
    std::vector<float> v = voicePhrases(4.0, -3, -60, 9);
    for (auto& s : v) s = std::min(1.f, std::max(-1.f, s * 1.5f));   // hard clipped
    CalibrationResult r = runCal(c, noise(2.0, -60, 10), v, 256);
    print("clipping", r);
    CHECK(!r.ok);
    CHECK(std::strstr(r.message, "clipping") != nullptr);
    CHECK(r.clippedSamples > 100);
    CHECK(r.suggestedInputGainDb < -1);
    CHECK(r.voicePeakDb > -0.1f);
}

static void testTooQuietAndNoVoice() {
    std::printf("-- too quiet / no voice\n");
    {
        Calibrator c(SR);
        CalibrationResult r = runCal(c, noise(2.0, -100, 11), voicePhrases(4.0, -60, -100, 12), 256);
        print("quiet", r);
        CHECK(!r.ok);
        CHECK(std::strstr(r.message, "quiet") != nullptr);
        CHECK(r.suggestedInputGainDb == 24.f);
    }
    {
        Calibrator c(SR);
        CalibrationResult r = runCal(c, noise(2.0, -60, 13), noise(4.0, -60, 14), 256);
        print("no voice", r);
        CHECK(!r.ok);
        CHECK(std::strstr(r.message, "No voice") != nullptr);
    }
    {
        // digital silence as the noise floor is fine
        Calibrator c(SR);
        CalibrationResult r = runCal(c, testsig::silence(SR, 2.0), voicePhrases(4.0, -18, -200, 15), 256);
        print("digital silence", r);
        CHECK(r.ok);
        CHECK(r.noiseFloorDb <= -119.f);
        checkOrdering(r);
    }
}

static void testHum() {
    std::printf("-- hum in the noise floor\n");
    std::vector<float> q = testsig::silence(SR, 2.0);
    for (size_t i = 0; i < q.size(); ++i) q[i] = float(0.0014 * std::sin(2 * testsig::kPi * 50.0 * i / SR) + 0.0007 * std::sin(2 * testsig::kPi * 150.0 * i / SR));
    testsig::addNoise(q, 1e-6, 16);
    Calibrator c(SR);
    CalibrationResult r = runCal(c, q, voicePhrases(4.0, -20, -100, 17), 256);
    print("hum", r);
    CHECK(r.noiseFlatness < 0.1f);
    CHECK(r.ok);
    checkOrdering(r);
}

int main() {
    testTypical();
    testPhases();
    testTooNoisy();
    testClipping();
    testTooQuietAndNoVoice();
    testHum();
    TEST_MAIN_END();
}
