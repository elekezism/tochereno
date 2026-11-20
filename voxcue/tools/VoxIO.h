#pragma once
// VoxCue offline I/O helpers (header-only, no dependencies): a small WAV reader/writer and a Standard MIDI
// File (SMF) writer. Used by tools/voxcue_cli.cpp and by tests/test_realism.cpp.
//
// WAV reader: RIFF/WAVE, PCM 8/16/24/32-bit integer, IEEE float 32/64-bit, WAVE_FORMAT_EXTENSIBLE with a PCM or
// float sub-format, any channel count (mixed down to mono by averaging). Unknown chunks are skipped.
// SMF writer: format 1, one conductor track (tempo, 4/4 time signature) plus any number of event tracks.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace voxio {

struct Wav {
    double sampleRate = 0;
    int channels = 0;
    int bits = 0;
    bool isFloat = false;
    std::vector<float> mono;   // channel average
};

namespace detail {
inline uint32_t le32(const unsigned char* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
inline uint16_t le16(const unsigned char* p) { return uint16_t(p[0] | p[1] << 8); }
} // namespace detail

// Parses a WAV image in memory. Returns false and sets `err` on failure.
inline bool parseWav(const std::vector<unsigned char>& d, Wav& w, std::string& err) {
    using namespace detail;
    if (d.size() < 12 || std::string(d.begin(), d.begin() + 4) != "RIFF" || std::string(d.begin() + 8, d.begin() + 12) != "WAVE") {
        err = "not a RIFF/WAVE file";
        return false;
    }
    size_t p = 12;
    int fmtTag = 0, ch = 0, bits = 0, blockAlign = 0;
    uint32_t sr = 0;
    bool haveFmt = false;
    const unsigned char* data = nullptr;
    size_t dataLen = 0;
    while (p + 8 <= d.size()) {
        const std::string id(d.begin() + long(p), d.begin() + long(p) + 4);
        size_t len = le32(&d[p + 4]);
        const size_t body = p + 8;
        if (body + len > d.size()) len = d.size() - body;   // tolerate truncated files / streaming headers
        if (id == "fmt " && len >= 16) {
            fmtTag = le16(&d[body]);
            ch = le16(&d[body + 2]);
            sr = le32(&d[body + 4]);
            blockAlign = le16(&d[body + 12]);
            bits = le16(&d[body + 14]);
            if (fmtTag == 0xFFFE && len >= 40) fmtTag = le16(&d[body + 24]);   // sub-format GUID starts with the tag
            haveFmt = true;
        } else if (id == "data") {
            data = &d[body];
            dataLen = len;
        }
        p = body + len + (len & 1);
    }
    if (!haveFmt) { err = "missing fmt chunk"; return false; }
    if (!data) { err = "missing data chunk"; return false; }
    if (ch < 1 || sr < 1000 || sr > 768000) { err = "unsupported channel count or sample rate"; return false; }
    const bool isFloat = fmtTag == 3;
    if (!(fmtTag == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32)) && !(isFloat && (bits == 32 || bits == 64))) {
        err = "unsupported sample format (need 8/16/24/32-bit PCM or 32/64-bit float), tag " + std::to_string(fmtTag) +
              " bits " + std::to_string(bits);
        return false;
    }
    const int bps = bits / 8;
    if (blockAlign < bps * ch) blockAlign = bps * ch;
    const size_t frames = dataLen / size_t(blockAlign);
    w.sampleRate = sr; w.channels = ch; w.bits = bits; w.isFloat = isFloat;
    w.mono.assign(frames, 0.0f);
    for (size_t f = 0; f < frames; ++f) {
        double acc = 0;
        for (int c = 0; c < ch; ++c) {
            const unsigned char* s = data + f * size_t(blockAlign) + size_t(c * bps);
            double v = 0;
            if (isFloat) {
                if (bits == 32) { float x; uint32_t u = le32(s); std::memcpy(&x, &u, 4); v = x; }
                else { double x; uint64_t u = uint64_t(le32(s)) | uint64_t(le32(s + 4)) << 32; std::memcpy(&x, &u, 8); v = x; }
            } else if (bits == 8) v = (int(s[0]) - 128) / 128.0;
            else if (bits == 16) v = int16_t(le16(s)) / 32768.0;
            else if (bits == 24) v = int32_t(uint32_t(s[0]) << 8 | uint32_t(s[1]) << 16 | uint32_t(s[2]) << 24) / 2147483648.0;
            else v = int32_t(le32(s)) / 2147483648.0;
            acc += std::isfinite(v) ? v : 0.0;
        }
        w.mono[f] = float(acc / ch);
    }
    return true;
}

inline bool readWav(const std::string& path, Wav& w, std::string& err) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) { err = "cannot open " + path; return false; }
    std::vector<unsigned char> d;
    unsigned char tmp[65536];
    size_t n;
    while ((n = std::fread(tmp, 1, sizeof tmp, f)) > 0) d.insert(d.end(), tmp, tmp + n);
    std::fclose(f);
    return parseWav(d, w, err);
}

// Writes mono 16-bit PCM (bits = 16) or 32-bit float (bits = 32).
inline bool writeWav(const std::string& path, const std::vector<float>& x, int sampleRate, int bits = 16) {
    std::vector<unsigned char> d;
    auto put32 = [&](uint32_t v) { for (int i = 0; i < 4; ++i) d.push_back(uint8_t(v >> (8 * i))); };
    auto put16 = [&](uint16_t v) { d.push_back(uint8_t(v)); d.push_back(uint8_t(v >> 8)); };
    const uint32_t bps = uint32_t(bits / 8), dataLen = uint32_t(x.size()) * bps;
    d.insert(d.end(), {'R', 'I', 'F', 'F'}); put32(36 + dataLen);
    d.insert(d.end(), {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '}); put32(16);
    put16(bits == 32 ? 3 : 1); put16(1); put32(uint32_t(sampleRate)); put32(uint32_t(sampleRate) * bps); put16(uint16_t(bps)); put16(uint16_t(bits));
    d.insert(d.end(), {'d', 'a', 't', 'a'}); put32(dataLen);
    for (float v : x) {
        if (bits == 32) { uint32_t u; std::memcpy(&u, &v, 4); put32(u); }
        else put16(uint16_t(int16_t(std::lround(std::clamp(double(v), -1.0, 32767.0 / 32768.0) * 32768.0))));
    }
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const bool ok = std::fwrite(d.data(), 1, d.size(), f) == d.size();
    return std::fclose(f) == 0 && ok;
}

// Linear-interpolation resampler (good enough for feeding training examples recorded at another rate).
inline std::vector<float> resampleLinear(const std::vector<float>& x, double from, double to) {
    if (x.empty() || from == to || from <= 0 || to <= 0) return x;
    const size_t n = size_t(double(x.size()) * to / from);
    std::vector<float> y(n);
    for (size_t i = 0; i < n; ++i) {
        const double s = double(i) * from / to;
        const size_t k = size_t(s);
        const double fr = s - double(k);
        const float a = x[std::min(k, x.size() - 1)], b = x[std::min(k + 1, x.size() - 1)];
        y[i] = float(a + (b - a) * fr);
    }
    return y;
}

// ---------------------------------------------------------------------------------------------------------------
// Standard MIDI File writer.
struct SmfEvent {
    uint32_t tick = 0;
    std::vector<uint8_t> bytes;   // complete message (status + data), or meta event (0xFF type len data)
};

struct SmfTrack {
    std::string name;
    std::vector<SmfEvent> events;
};

namespace detail {
inline void putVlq(std::vector<uint8_t>& d, uint32_t v) {
    uint8_t buf[5];
    int n = 0;
    buf[n++] = uint8_t(v & 0x7F);
    while ((v >>= 7) != 0) buf[n++] = uint8_t(0x80 | (v & 0x7F));
    while (n) d.push_back(buf[--n]);
}
inline void putBE32(std::vector<uint8_t>& d, uint32_t v) { for (int i = 3; i >= 0; --i) d.push_back(uint8_t(v >> (8 * i))); }
inline void putBE16(std::vector<uint8_t>& d, uint16_t v) { d.push_back(uint8_t(v >> 8)); d.push_back(uint8_t(v)); }
// Same-tick ordering: meta, note-offs, then everything else, then note-ons (so a re-struck note is not cut).
inline int orderClass(const std::vector<uint8_t>& b) {
    if (b.empty() || b[0] == 0xFF) return 0;
    const uint8_t s = b[0] & 0xF0;
    if (s == 0x80 || (s == 0x90 && b.size() > 2 && b[2] == 0)) return 1;
    if (s == 0x90) return 3;
    return 2;
}
} // namespace detail

// Builds a complete format-1 SMF: track 0 = conductor (tempo bpm, 4/4), then `tracks`.
inline std::vector<uint8_t> buildSmf(std::vector<SmfTrack> tracks, int ppq = 960, double bpm = 120.0) {
    using namespace detail;
    std::vector<uint8_t> out;
    out.insert(out.end(), {'M', 'T', 'h', 'd'});
    putBE32(out, 6);
    putBE16(out, 1);
    putBE16(out, uint16_t(tracks.size() + 1));
    putBE16(out, uint16_t(ppq));

    SmfTrack cond;
    cond.name = "VoxCue";
    const uint32_t usPerQ = uint32_t(std::lround(60000000.0 / bpm));
    cond.events.push_back({0, {0xFF, 0x51, 0x03, uint8_t(usPerQ >> 16), uint8_t(usPerQ >> 8), uint8_t(usPerQ)}});
    cond.events.push_back({0, {0xFF, 0x58, 0x04, 0x04, 0x02, 0x18, 0x08}});
    tracks.insert(tracks.begin(), cond);

    for (auto& t : tracks) {
        std::stable_sort(t.events.begin(), t.events.end(), [](const SmfEvent& a, const SmfEvent& b) {
            if (a.tick != b.tick) return a.tick < b.tick;
            return orderClass(a.bytes) < orderClass(b.bytes);
        });
        std::vector<uint8_t> body;
        putVlq(body, 0);
        body.insert(body.end(), {0xFF, 0x03});
        putVlq(body, uint32_t(t.name.size()));
        body.insert(body.end(), t.name.begin(), t.name.end());
        uint32_t last = 0;
        for (const auto& e : t.events) {
            putVlq(body, e.tick - last);
            last = e.tick;
            body.insert(body.end(), e.bytes.begin(), e.bytes.end());
        }
        putVlq(body, 0);
        body.insert(body.end(), {0xFF, 0x2F, 0x00});
        out.insert(out.end(), {'M', 'T', 'r', 'k'});
        putBE32(out, uint32_t(body.size()));
        out.insert(out.end(), body.begin(), body.end());
    }
    return out;
}

inline bool writeFile(const std::string& path, const std::vector<uint8_t>& d) {
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const bool ok = std::fwrite(d.data(), 1, d.size(), f) == d.size();
    return std::fclose(f) == 0 && ok;
}

} // namespace voxio
