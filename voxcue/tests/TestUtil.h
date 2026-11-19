#pragma once
// Tiny test helpers + synthetic signal generators shared by all tests.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

static int g_failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); ++g_failures; } } while (0)
#define CHECK_NEAR(a, b, tol) do { double _a=(a), _b=(b); if (std::fabs(_a-_b) > (tol)) { std::printf("FAIL %s:%d  %s=%g vs %s=%g (tol %g)\n", __FILE__, __LINE__, #a, _a, #b, _b, (double)(tol)); ++g_failures; } } while (0)
#define TEST_MAIN_END() do { std::printf(g_failures ? "%d FAILURE(S)\n" : "ALL PASSED\n", g_failures); return g_failures ? 1 : 0; } while (0)

namespace testsig {
constexpr double kPi = 3.14159265358979323846;

// Harmonic "voice-like" tone: fundamental + decaying harmonics, optional vibrato.
inline std::vector<float> voice(double sr, double hz, double seconds, double amp = 0.3, double vibratoCents = 0, double vibHz = 5.5) {
    std::vector<float> y(size_t(sr * seconds));
    double ph = 0;
    for (size_t i = 0; i < y.size(); ++i) {
        double f = hz * std::pow(2.0, vibratoCents * std::sin(2 * kPi * vibHz * i / sr) / 1200.0);
        ph += 2 * kPi * f / sr;
        double s = 0;
        for (int h = 1; h <= 8; ++h) s += std::sin(h * ph) / (h * 1.3);
        y[i] = float(amp * s * 0.6);
    }
    return y;
}
inline std::vector<float> silence(double sr, double seconds) { return std::vector<float>(size_t(sr * seconds), 0.0f); }
inline void append(std::vector<float>& a, const std::vector<float>& b) { a.insert(a.end(), b.begin(), b.end()); }
inline void addNoise(std::vector<float>& y, double amp, unsigned seed = 1) {
    std::mt19937 g(seed); std::normal_distribution<float> n(0.f, 1.f);
    for (auto& v : y) v += float(amp) * n(g);
}
} // namespace testsig
