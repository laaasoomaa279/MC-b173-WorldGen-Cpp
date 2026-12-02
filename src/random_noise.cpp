#include "internal.hpp"

#include <array>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>

namespace {

thread_local char g_last_error[512] = {};

constexpr uint64_t kJavaMultiplier = 0x5DEECE66DULL;
constexpr uint64_t kJavaAddend     = 0xBULL;
constexpr uint64_t kJavaMask       = (1ULL << 48) - 1ULL;
constexpr double   kTwoPi          = 3.14159265358979323846 * 2.0;

const std::array<float, 65536>& notch_sin_table() noexcept {
    static const std::array<float, 65536> kTable = []() {
        std::array<float, 65536> t{};
        for (size_t i = 0; i < t.size(); ++i) {
            t[i] = static_cast<float>(std::sin(static_cast<double>(i) * kTwoPi / 65536.0));
        }
        return t;
    }();
    return kTable;
}

inline int32_t next_bits(wg_java_rng& rng, int bits) noexcept {
    rng.seed = (rng.seed * kJavaMultiplier + kJavaAddend) & kJavaMask;
    return static_cast<int32_t>(rng.seed >> (48 - bits));
}

inline double perlin_fade(double t) noexcept {
    return t * t * t * (t * (t * 6.0 - 15.0) + 10.0);
}

inline double perlin_lerp(double t, double a, double b) noexcept {
    return a + t * (b - a);
}

inline double perlin_grad(int hash, double x, double y, double z) noexcept {
    const int h = hash & 15;
    const double u = (h < 8) ? x : y;
    const double v = (h < 4) ? y : ((h == 12 || h == 14) ? x : z);
    return (((h & 1) == 0) ? u : -u) + (((h & 2) == 0) ? v : -v);
}

inline double perlin_grad2(int hash, double x, double z) noexcept {
    const int h = hash & 15;
    const double u = static_cast<double>(1 - ((h & 8) >> 3)) * x;
    const double v = (h < 4) ? 0.0 : ((h == 12 || h == 14) ? x : z);
    return (((h & 1) == 0) ? u : -u) + (((h & 2) == 0) ? v : -v);
}

void sample_octave_2d_slice(const wg_internal::PerlinOctave& oct, double* out,
                            double x_off, double z_off, int x_size, int z_size,
                            double x_scale, double z_scale, double inv_freq) noexcept {
    size_t idx = 0;
    for (int ix = 0; ix < x_size; ++ix) {
        double dx = (x_off + static_cast<double>(ix)) * x_scale + oct.x_coord;
        const int32_t xi = wg_internal::java_floor_double(dx);
        const int x_perm = xi & 255;
        dx -= static_cast<double>(xi);
        const double u = perlin_fade(dx);

        for (int iz = 0; iz < z_size; ++iz) {
            double dz = (z_off + static_cast<double>(iz)) * z_scale + oct.z_coord;
            const int32_t zi = wg_internal::java_floor_double(dz);
            const int z_perm = zi & 255;
            dz -= static_cast<double>(zi);
            const double w = perlin_fade(dz);

            const int a  = static_cast<int>(oct.perm[x_perm]);
            const int aa = static_cast<int>(oct.perm[a]) + z_perm;
            const int b  = static_cast<int>(oct.perm[x_perm + 1]);
            const int ba = static_cast<int>(oct.perm[b]) + z_perm;

            const double g00 = perlin_grad2(oct.perm[aa], dx, dz);
            const double g10 = perlin_grad(oct.perm[ba], dx - 1.0, 0.0, dz);
            const double g01 = perlin_grad(oct.perm[aa + 1], dx, 0.0, dz - 1.0);
            const double g11 = perlin_grad(oct.perm[ba + 1], dx - 1.0, 0.0, dz - 1.0);

            const double x0 = perlin_lerp(u, g00, g10);
            const double x1 = perlin_lerp(u, g01, g11);
            out[idx++] += perlin_lerp(w, x0, x1) * inv_freq;
        }
    }
}

void sample_octave_3d_slice(const wg_internal::PerlinOctave& oct, double* out,
                            double x_off, double y_off, double z_off,
                            int x_size, int y_size, int z_size,
                            double x_scale, double y_scale, double z_scale,
                            double inv_freq) noexcept {
    size_t idx = 0;
    int prev_yi = -1;
    double l00 = 0.0;
    double l10 = 0.0;
    double l01 = 0.0;
    double l11 = 0.0;

    for (int ix = 0; ix < x_size; ++ix) {
        double dx = (x_off + static_cast<double>(ix)) * x_scale + oct.x_coord;
        const int32_t xi = wg_internal::java_floor_double(dx);
        const int x_perm = xi & 255;
        dx -= static_cast<double>(xi);
        const double u = perlin_fade(dx);

        for (int iz = 0; iz < z_size; ++iz) {
            double dz = (z_off + static_cast<double>(iz)) * z_scale + oct.z_coord;
            const int32_t zi = wg_internal::java_floor_double(dz);
            const int z_perm = zi & 255;
            dz -= static_cast<double>(zi);
            const double w = perlin_fade(dz);

            for (int iy = 0; iy < y_size; ++iy) {
                double dy = (y_off + static_cast<double>(iy)) * y_scale + oct.y_coord;
                const int32_t yi_floor = wg_internal::java_floor_double(dy);
                const int y_perm = yi_floor & 255;
                dy -= static_cast<double>(yi_floor);
                const double v = perlin_fade(dy);

                if (iy == 0 || y_perm != prev_yi) {
                    prev_yi = y_perm;
                    const int a  = static_cast<int>(oct.perm[x_perm]) + y_perm;
                    const int aa = static_cast<int>(oct.perm[a]) + z_perm;
                    const int ab = static_cast<int>(oct.perm[a + 1]) + z_perm;
                    const int b  = static_cast<int>(oct.perm[x_perm + 1]) + y_perm;
                    const int ba = static_cast<int>(oct.perm[b]) + z_perm;
                    const int bb = static_cast<int>(oct.perm[b + 1]) + z_perm;

                    l00 = perlin_lerp(u,
                        perlin_grad(oct.perm[aa], dx, dy, dz),
                        perlin_grad(oct.perm[ba], dx - 1.0, dy, dz));
                    l10 = perlin_lerp(u,
                        perlin_grad(oct.perm[ab], dx, dy - 1.0, dz),
                        perlin_grad(oct.perm[bb], dx - 1.0, dy - 1.0, dz));
                    l01 = perlin_lerp(u,
                        perlin_grad(oct.perm[aa + 1], dx, dy, dz - 1.0),
                        perlin_grad(oct.perm[ba + 1], dx - 1.0, dy, dz - 1.0));
                    l11 = perlin_lerp(u,
                        perlin_grad(oct.perm[ab + 1], dx, dy - 1.0, dz - 1.0),
                        perlin_grad(oct.perm[bb + 1], dx - 1.0, dy - 1.0, dz - 1.0));
                }

                const double y0 = perlin_lerp(v, l00, l10);
                const double y1 = perlin_lerp(v, l01, l11);
                out[idx++] += perlin_lerp(w, y0, y1) * inv_freq;
            }
        }
    }
}

double perlin_eval_point_3d(const wg_internal::PerlinOctave& oct,
                            double x, double y, double z) noexcept {
    double dx = x + oct.x_coord;
    double dy = y + oct.y_coord;
    double dz = z + oct.z_coord;

    const int32_t xi = wg_internal::java_floor_double(dx);
    const int32_t yi = wg_internal::java_floor_double(dy);
    const int32_t zi = wg_internal::java_floor_double(dz);

    const int x_perm = xi & 255;
    const int y_perm = yi & 255;
    const int z_perm = zi & 255;

    dx -= static_cast<double>(xi);
    dy -= static_cast<double>(yi);
    dz -= static_cast<double>(zi);

    const double u = perlin_fade(dx);
    const double v = perlin_fade(dy);
    const double w = perlin_fade(dz);

    const int a  = static_cast<int>(oct.perm[x_perm]) + y_perm;
    const int aa = static_cast<int>(oct.perm[a]) + z_perm;
    const int ab = static_cast<int>(oct.perm[a + 1]) + z_perm;
    const int b  = static_cast<int>(oct.perm[x_perm + 1]) + y_perm;
    const int ba = static_cast<int>(oct.perm[b]) + z_perm;
    const int bb = static_cast<int>(oct.perm[b + 1]) + z_perm;

    const double y0z0 = perlin_lerp(u,
        perlin_grad(oct.perm[aa], dx, dy, dz),
        perlin_grad(oct.perm[ba], dx - 1.0, dy, dz));
    const double y1z0 = perlin_lerp(u,
        perlin_grad(oct.perm[ab], dx, dy - 1.0, dz),
        perlin_grad(oct.perm[bb], dx - 1.0, dy - 1.0, dz));
    const double y0z1 = perlin_lerp(u,
        perlin_grad(oct.perm[aa + 1], dx, dy, dz - 1.0),
        perlin_grad(oct.perm[ba + 1], dx - 1.0, dy, dz - 1.0));
    const double y1z1 = perlin_lerp(u,
        perlin_grad(oct.perm[ab + 1], dx, dy - 1.0, dz - 1.0),
        perlin_grad(oct.perm[bb + 1], dx - 1.0, dy - 1.0, dz - 1.0));

    return perlin_lerp(w, perlin_lerp(v, y0z0, y1z0), perlin_lerp(v, y0z1, y1z1));
}

} // namespace

namespace wg_internal {

void set_error(const char* fmt, ...) {
    if (!fmt) {
        g_last_error[0] = '\0';
        return;
    }
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(g_last_error, sizeof(g_last_error), fmt, args);
    va_end(args);
    g_last_error[sizeof(g_last_error) - 1] = '\0';
}

void clear_error() {
    g_last_error[0] = '\0';
}

const char* get_error() {
    return g_last_error;
}

float notch_sin(float rad) noexcept {
    const int32_t idx = java_double_to_int32(static_cast<double>(rad) * 10430.378350470453) & 65535;
    return notch_sin_table()[static_cast<size_t>(idx)];
}

float notch_cos(float rad) noexcept {
    const int32_t idx = java_double_to_int32(static_cast<double>(rad) * 10430.378350470453 + 16384.0) & 65535;
    return notch_sin_table()[static_cast<size_t>(idx)];
}

void init_perlin_octave(PerlinOctave& oct, wg_java_rng& rng) noexcept {
    oct.x_coord = wg_rng_next_double(&rng) * 256.0;
    oct.y_coord = wg_rng_next_double(&rng) * 256.0;
    oct.z_coord = wg_rng_next_double(&rng) * 256.0;

    for (int i = 0; i < 256; ++i) {
        oct.perm[i] = static_cast<uint8_t>(i);
    }
    for (int i = 0; i < 256; ++i) {
        const int32_t j = wg_rng_next_int_bound(&rng, 256 - i) + i;
        const uint8_t tmp = oct.perm[i];
        oct.perm[i] = oct.perm[j];
        oct.perm[j] = tmp;
        oct.perm[i + 256] = oct.perm[i];
    }
}

void init_octave_perlin(OctavePerlin& gen, wg_java_rng& rng, int num_octaves) noexcept {
    if (num_octaves < 0) {
        num_octaves = 0;
    } else if (num_octaves > OctavePerlin::kMaxOctaves) {
        num_octaves = OctavePerlin::kMaxOctaves;
    }
    gen.count = num_octaves;
    for (int i = 0; i < gen.count; ++i) {
        init_perlin_octave(gen.octaves[static_cast<size_t>(i)], rng);
    }
}

void sample_perlin_3d(const OctavePerlin& gen, double* out, double x_off, double y_off, double z_off,
                      int x_size, int y_size, int z_size,
                      double x_scale, double y_scale, double z_scale) noexcept {
    if (!out || x_size <= 0 || y_size <= 0 || z_size <= 0) {
        return;
    }
    const size_t total = static_cast<size_t>(x_size) * static_cast<size_t>(y_size) * static_cast<size_t>(z_size);
    for (size_t i = 0; i < total; ++i) {
        out[i] = 0.0;
    }

    double freq = 1.0;
    for (int oct_idx = 0; oct_idx < gen.count; ++oct_idx) {
        const PerlinOctave& oct = gen.octaves[static_cast<size_t>(oct_idx)];
        const double inv_freq = 1.0 / freq;
        if (y_size == 1) {
            sample_octave_2d_slice(oct, out, x_off, z_off, x_size, z_size,
                                   x_scale * freq, z_scale * freq, inv_freq);
        } else {
            sample_octave_3d_slice(oct, out, x_off, y_off, z_off,
                                   x_size, y_size, z_size,
                                   x_scale * freq, y_scale * freq, z_scale * freq, inv_freq);
        }
        freq /= 2.0;
    }
}

void sample_perlin_2d(const OctavePerlin& gen, double* out, int x_off, int z_off,
                      int x_size, int z_size, double x_scale, double z_scale) noexcept {
    sample_perlin_3d(gen, out,
                     static_cast<double>(x_off), 10.0, static_cast<double>(z_off),
                     x_size, 1, z_size,
                     x_scale, 1.0, z_scale);
}

double sample_perlin_point(const OctavePerlin& gen, double x, double z) noexcept {
    double sum = 0.0;
    double freq = 1.0;
    for (int oct_idx = 0; oct_idx < gen.count; ++oct_idx) {
        const PerlinOctave& oct = gen.octaves[static_cast<size_t>(oct_idx)];
        sum += perlin_eval_point_3d(oct, x * freq, 0.0, z * freq) / freq;
        freq *= 0.5;
    }
    return sum;
}

} // namespace wg_internal

extern "C" {

const char* wg_last_error(void) {
    return wg_internal::get_error();
}

void wg_rng_seed(wg_java_rng* rng, int64_t seed) {
    if (!rng) {
        wg_internal::set_error("wg_rng_seed: rng pointer is null");
        return;
    }
    rng->seed = (static_cast<uint64_t>(seed) ^ kJavaMultiplier) & kJavaMask;
    rng->has_next_gaussian = false;
    rng->next_gaussian = 0.0;
}

int32_t wg_rng_next_int(wg_java_rng* rng) {
    if (!rng) {
        wg_internal::set_error("wg_rng_next_int: rng pointer is null");
        return 0;
    }
    return next_bits(*rng, 32);
}

int32_t wg_rng_next_int_bound(wg_java_rng* rng, int32_t bound) {
    if (!rng) {
        wg_internal::set_error("wg_rng_next_int_bound: rng pointer is null");
        return 0;
    }
    if (bound <= 0) {
        wg_internal::set_error("wg_rng_next_int_bound: bound must be positive (%d)", bound);
        return 0;
    }
    if ((bound & -bound) == bound) {
        return static_cast<int32_t>(
            (static_cast<int64_t>(bound) * static_cast<int64_t>(next_bits(*rng, 31))) >> 31);
    }

    int32_t bits = 0;
    int32_t val = 0;
    int32_t check = 0;
    do {
        bits = next_bits(*rng, 31);
        val = bits % bound;
        check = static_cast<int32_t>(static_cast<uint32_t>(bits - val) + static_cast<uint32_t>(bound - 1));
    } while (check < 0);
    return val;
}

int64_t wg_rng_next_long(wg_java_rng* rng) {
    if (!rng) {
        wg_internal::set_error("wg_rng_next_long: rng pointer is null");
        return 0;
    }
    const int64_t high = static_cast<int64_t>(next_bits(*rng, 32));
    const int64_t low  = static_cast<int64_t>(next_bits(*rng, 32));
    return static_cast<int64_t>((static_cast<uint64_t>(high) << 32) + static_cast<uint64_t>(low));
}

float wg_rng_next_float(wg_java_rng* rng) {
    if (!rng) {
        wg_internal::set_error("wg_rng_next_float: rng pointer is null");
        return 0.0f;
    }
    return static_cast<float>(next_bits(*rng, 24)) / static_cast<float>(1 << 24);
}

double wg_rng_next_double(wg_java_rng* rng) {
    if (!rng) {
        wg_internal::set_error("wg_rng_next_double: rng pointer is null");
        return 0.0;
    }
    const int64_t high = static_cast<int64_t>(next_bits(*rng, 26)) << 27;
    const int64_t low  = static_cast<int64_t>(next_bits(*rng, 27));
    return static_cast<double>(high + low) / static_cast<double>(1LL << 53);
}

double wg_rng_next_gaussian(wg_java_rng* rng) {
    if (!rng) {
        wg_internal::set_error("wg_rng_next_gaussian: rng pointer is null");
        return 0.0;
    }
    if (rng->has_next_gaussian) {
        rng->has_next_gaussian = false;
        return rng->next_gaussian;
    }

    double v1 = 0.0;
    double v2 = 0.0;
    double s  = 0.0;
    do {
        v1 = 2.0 * wg_rng_next_double(rng) - 1.0;
        v2 = 2.0 * wg_rng_next_double(rng) - 1.0;
        s = v1 * v1 + v2 * v2;
    } while (s >= 1.0 || s == 0.0);

    const double multiplier = std::sqrt(-2.0 * std::log(s) / s);
    rng->next_gaussian = v2 * multiplier;
    rng->has_next_gaussian = true;
    return v1 * multiplier;
}

} // extern "C"
