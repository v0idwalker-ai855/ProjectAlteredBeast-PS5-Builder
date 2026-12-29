// Four times larger, with edges drawn anew instead of smeared: Real-ESRGAN's small network (SRVGGNetCompact, "realesr-general-x4v3" by Xintao Wang
// and others, BSD-3-Clause), run on the processor. Weights: half floats, layer after layer (scripts/make_upscaler.py).
#pragma once
#include <immintrin.h>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <functional>
#include <thread>
#include <vector>

class Upscaler {
    static constexpr int F = 64;
    struct Layer { int in, out; std::vector<float> weight, bias, slope; };  // weight: 3 x 3 x in x out
    std::vector<Layer> layers_;
    static float half(std::uint16_t h) {
        const std::uint32_t sign = (h & 0x8000u) << 16, e = h >> 10 & 31, m = h & 1023;
        if (!e) return (sign ? -1.f : 1.f) * (float)m / 16777216.f;
        const std::uint32_t bits = sign | (e + 112) << 23 | m << 13;
        float f;
        std::memcpy(&f, &bits, 4);
        return f;
    }
    // one row; `from` has a margin of one pixel on each side. `group` outputs at once: as many as stay in registers
#define UPSCALER_ROW(name, attributes, group)                                                                                                  \
    attributes static void name(const float *const *rows, float *to, int width, const Layer &l) {                                          \
        typedef float V __attribute__((vector_size(group * 4), aligned(4)));                                                                      \
        for (int x = 0; x < width; ++x, to += l.out)                                                                                       \
            for (int o = 0; o < l.out; o += group) {                                                                                          \
                V sum = *(const V *)&l.bias[o];                                                                                            \
                const float *w = &l.weight[o];                                                                                             \
                for (int r = 0; r < 3; ++r) {                                                                                              \
                    const float *p = rows[r] + x * l.in;                                                                                   \
                    for (int k = 0; k < 3 * l.in; ++k, w += l.out) sum += p[k] * *(const V *)w;                                            \
                }                                                                                                                          \
                if (!l.slope.empty()) {                                                                                                    \
                    const V low = sum * *(const V *)&l.slope[o];                                                                           \
                    sum = sum > 0 ? sum : low;                                                                                             \
                }                                                                                                                          \
                *(V *)&to[o] = sum;                                                                                                        \
            }                                                                                                                              \
    }
    UPSCALER_ROW(row_plain, , 32)
    UPSCALER_ROW(row_fast, __attribute__((target("avx2,fma"))), 64)
#undef UPSCALER_ROW

public:
    explicit Upscaler(const std::vector<std::uint8_t> &file) {
        const std::size_t count = file.size() / 2, first = 3 * F * 9 + 2 * F, middle = F * F * 9 + 2 * F, last = F * 48 * 9 + 48;
        if (count < first + last || (count - first - last) % middle) return;
        std::size_t at = 0;
        const auto take = [&](std::vector<float> &v, std::size_t n) {
            v.resize(n);
            for (float &f : v) { std::uint16_t h; std::memcpy(&h, &file[at], 2), at += 2, f = half(h); }
        };
        const int hidden = (int)((count - first - last) / middle);
        for (int i = 0; i < hidden + 2; ++i) {
            Layer l{i ? F : 3, F, {}, {}, {}};
            const int out = i <= hidden ? F : 48;
            take(l.weight, (std::size_t)9 * l.in * out), take(l.bias, out);
            if (out < F) {  // the last one has 48 results; the others stay 0
                std::vector<float> wide((std::size_t)9 * l.in * F);
                for (int k = 0; k < 9 * l.in; ++k) std::copy_n(&l.weight[(std::size_t)k * out], out, &wide[(std::size_t)k * F]);
                l.weight.swap(wide), l.bias.resize(F);
            }
            if (i <= hidden) take(l.slope, F);
            layers_.push_back(std::move(l));
        }
    }
    bool force_plain = false;  // for tests
    explicit operator bool() const { return !layers_.empty(); }
    // `px`: blue in the low byte. Returns (4 w) x (4 h). `stop` is asked now and then; what is returned then is not complete
    std::vector<std::uint32_t> run(const std::vector<std::uint32_t> &px, int w, int h, const std::function<bool()> &stop = {}) const {
        constexpr int kTile = 240, kEdge = 18;
        std::vector<std::uint32_t> out((std::size_t)w * h * 16);
        const int across = (w + kTile - 1) / kTile, down = (h + kTile - 1) / kTile;
        const bool fast = !force_plain && __builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma");
        std::atomic<int> next{0};
        const auto work = [&] {
            std::vector<float> a, b;
            for (int t; (t = next++) < across * down && !(stop && stop());) {
                const int x0 = t % across * kTile, y0 = t / across * kTile, tw = std::min(kTile, w - x0), th = std::min(kTile, h - y0), W = tw + 2 * kEdge, H = th + 2 * kEdge;
                const auto pixel = [&](int x, int y) { return px[(std::size_t)std::clamp(y, 0, h - 1) * w + std::clamp(x, 0, w - 1)]; };
                a.assign((std::size_t)(W + 2) * (H + 2) * 3, 0.f);
                for (int y = 0; y < H + 2; ++y)
                    for (int x = 0; x < W + 2; ++x)
                        for (int c = 0; c < 3; ++c) a[((std::size_t)y * (W + 2) + x) * 3 + c] = (pixel(x0 + x - kEdge - 1, y0 + y - kEdge - 1) >> (16 - 8 * c) & 255) / 255.f;  // red first
                for (const Layer &l : layers_) {
                    b.assign((std::size_t)(W + 2) * (H + 2) * l.out, 0.f);
                    for (int y = 0; y < H; ++y) {
                        const float *rows[3];
                        for (int r = 0; r < 3; ++r) rows[r] = &a[(std::size_t)(y + r) * (W + 2) * l.in];
                        (fast ? row_fast : row_plain)(rows, &b[((std::size_t)(y + 1) * (W + 2) + 1) * l.out], W, l);
                    }
                    a.swap(b);
                }
                for (int y = 0; y < th; ++y)
                    for (int x = 0; x < tw; ++x) {
                        const float *f = &a[((std::size_t)(y + kEdge + 1) * (W + 2) + x + kEdge + 1) * F];
                        const std::uint32_t base = pixel(x0 + x, y0 + y);
                        for (int k = 0; k < 16; ++k) {
                            std::uint32_t v = 0xFF000000u;
                            for (int c = 0; c < 3; ++c) v |= (std::uint32_t)std::clamp((int)((base >> (16 - 8 * c) & 255) + f[c * 16 + k] * 255 + .5f), 0, 255) << (16 - 8 * c);
                            out[(std::size_t)((y0 + y) * 4 + k / 4) * w * 4 + (x0 + x) * 4 + k % 4] = v;
                        }
                    }
            }
        };
        std::vector<std::thread> threads;
        for (unsigned t = 1; t < std::max(1u, std::thread::hardware_concurrency()); ++t) threads.emplace_back(work);
        work();
        for (std::thread &t : threads) t.join();
        return out;
    }
};
