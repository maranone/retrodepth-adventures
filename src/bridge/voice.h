// SPDX-License-Identifier: GPL-3.0-or-later
// Speech from the place where the speaker stands: the ear on the far side hears it later, softer and duller.
#pragma once
#include "audio/audiostream.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace rds {

// Where the speaker is, seen from the player's head; written by the app every frame. All zero and gain 1: as recorded.
struct VoicePlace { std::atomic<float> side{0}, behind{0}, gain{1}; };   // side: -1 left ear .. 1 right ear
inline VoicePlace g_voice;

class VoiceStream final : public Audio::AudioStream {
    Audio::AudioStream *in; const bool owned; const int rate; std::vector<std::int16_t> raw;
    static constexpr int kRing = 256; float ring[kRing] = {}; unsigned at = 0;
    float side = g_voice.side, behind = g_voice.behind, gain = g_voice.gain, low[2] = {};
    double heard[2] = {}, sides = 0, gains = 0; long n = 0;               // for the tests
public:
    VoiceStream(Audio::AudioStream *s, bool own) : in(s), owned(own), rate(s->getRate()) {}
    ~VoiceStream() override {
        if (n && std::getenv("RDS_SOUND")) std::fprintf(stderr, "VOICE %.1f s, side %.2f, gain %.2f, left %.0f, right %.0f\n", n / (double)rate, sides / n, gains / n, std::sqrt(heard[0] / n), std::sqrt(heard[1] / n));
        if (owned) delete in;
    }
    bool isStereo() const override { return true; }
    int getRate() const override { return rate; }
    bool endOfData() const override { return in->endOfData(); }
    bool endOfStream() const override { return in->endOfStream(); }
    int readBuffer(std::int16_t *out, const int count) override {
        const int c = in->isStereo() ? 2 : 1; raw.resize((std::size_t)(count / 2) * c);
        const int got = in->readBuffer(raw.data(), (int)raw.size()); if (got <= 0) return got;
        const float want[3] = {g_voice.side, g_voice.behind, g_voice.gain}, glide = 1 - std::exp(-1 / (.03f * rate));
        for (int i = 0; i < got / c; ++i) {
            side += (want[0] - side) * glide; behind += (want[1] - behind) * glide; gain += (want[2] - gain) * glide;
            ring[at % kRing] = c == 2 ? .5f * (raw[2 * i] + raw[2 * i + 1]) : raw[i];
            for (int e = 0; e < 2; ++e) {
                const float far_ = std::max(0.f, e ? -side : side), near_ = std::max(0.f, e ? side : -side);
                const float d = far_ * .00066f * rate; const unsigned k = (unsigned)d; const float f = d - k;   // later by up to 0.66 ms
                const float x = ring[(at - k) % kRing] * (1 - f) + ring[(at - k - 1) % kRing] * f;
                const float cut = 9000 - 6500 * far_ - 2500 * behind;                                       // duller, in Hz
                low[e] += (x - low[e]) * std::min(1.f, 1 - std::exp(-6.2832f * cut / rate));
                const float dull = std::min(1.f, far_ + .5f * behind), y = (x + (low[e] - x) * dull) * gain * (1 + .2f * near_ - .5f * far_ - .12f * behind);
                heard[e] += (double)y * y; out[2 * i + e] = (std::int16_t)std::clamp(y, -32767.f, 32767.f);
            }
            ++at; ++n; sides += side; gains += gain;
        }
        return got / c * 2;
    }
};

} // namespace rds
