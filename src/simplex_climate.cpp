#include "internal.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

constexpr int kGrad3[12][3] = {
    { 1,  1, 0}, {-1,  1, 0}, { 1, -1, 0}, {-1, -1, 0},
    { 1,  0, 1}, {-1,  0, 1}, { 1,  0,-1}, {-1,  0,-1},
    { 0,  1, 1}, { 0, -1, 1}, { 0,  1,-1}, { 0, -1,-1}
};

void init_simplex_octave(wg_internal::SimplexOctave& oct, wg_java_rng& rng) noexcept {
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

inline double simplex_dot2(const int g[3], double x, double y) noexcept {
    return static_cast<double>(g[0]) * x + static_cast<double>(g[1]) * y;
}

inline double corner_contribution(const uint8_t perm[512], int perm_idx, double x, double y) noexcept {
    double t = 0.5 - x * x - y * y;
    if (t < 0.0) {
        return 0.0;
    }
    t *= t;
    const int gi = static_cast<int>(perm[perm_idx]) % 12;
    return t * t * simplex_dot2(kGrad3[gi], x, y);
}

void add_simplex_octave(const wg_internal::SimplexOctave& oct, double* out,
                        double x_off, double z_off, int width, int depth,
                        double x_scale, double z_scale, double amp) noexcept {
    const double sqrt3 = std::sqrt(3.0);
    const double F2 = 0.5 * (sqrt3 - 1.0);
    const double G2 = (3.0 - sqrt3) / 6.0;

    size_t idx = 0;
    for (int ix = 0; ix < width; ++ix) {
        const double d = (x_off + static_cast<double>(ix)) * x_scale + oct.x_coord;
        for (int iz = 0; iz < depth; ++iz) {
            const double d1 = (z_off + static_cast<double>(iz)) * z_scale + oct.z_coord;

            const double s = (d + d1) * F2;
            const int32_t i = wg_internal::java_floor_double(d + s);
            const int32_t j = wg_internal::java_floor_double(d1 + s);

            const double t = static_cast<double>(static_cast<int64_t>(i) + static_cast<int64_t>(j)) * G2;
            const double x0_origin = static_cast<double>(i) - t;
            const double y0_origin = static_cast<double>(j) - t;
            const double x0 = d - x0_origin;
            const double y0 = d1 - y0_origin;

            const int i1 = (x0 > y0) ? 1 : 0;
            const int j1 = (x0 > y0) ? 0 : 1;

            const double x1 = (x0 - static_cast<double>(i1)) + G2;
            const double y1 = (y0 - static_cast<double>(j1)) + G2;
            const double x2 = (x0 - 1.0) + 2.0 * G2;
            const double y2 = (y0 - 1.0) + 2.0 * G2;

            const int ii = i & 255;
            const int jj = j & 255;

            const double n0 = corner_contribution(oct.perm, ii + static_cast<int>(oct.perm[jj]), x0, y0);
            const double n1 = corner_contribution(oct.perm, ii + i1 + static_cast<int>(oct.perm[jj + j1]), x1, y1);
            const double n2 = corner_contribution(oct.perm, ii + 1 + static_cast<int>(oct.perm[jj + 1]), x2, y2);

            out[idx++] += 70.0 * (n0 + n1 + n2) * amp;
        }
    }
}

void sample_octave_simplex(const wg_internal::OctaveSimplex& gen, double* out,
                           double x_off, double z_off, int width, int depth,
                           double x_scale, double z_scale, double freq_decay, double amp_decay) noexcept {
    const size_t total = static_cast<size_t>(width) * static_cast<size_t>(depth);
    for (size_t i = 0; i < total; ++i) {
        out[i] = 0.0;
    }

    const double scaled_x = x_scale / 1.5;
    const double scaled_z = z_scale / 1.5;
    double amp_scale = 1.0;
    double freq_scale = 1.0;

    for (int i = 0; i < gen.count; ++i) {
        add_simplex_octave(gen.octaves[static_cast<size_t>(i)], out,
                           x_off, z_off, width, depth,
                           scaled_x * freq_scale, scaled_z * freq_scale, 0.55 / amp_scale);
        freq_scale *= freq_decay;
        amp_scale *= amp_decay;
    }
}

} // namespace

namespace wg_internal {

void init_octave_simplex(OctaveSimplex& gen, wg_java_rng& rng, int num_octaves) noexcept {
    if (num_octaves < 0) {
        num_octaves = 0;
    } else if (num_octaves > OctaveSimplex::kMaxOctaves) {
        num_octaves = OctaveSimplex::kMaxOctaves;
    }
    gen.count = num_octaves;
    for (int i = 0; i < gen.count; ++i) {
        init_simplex_octave(gen.octaves[static_cast<size_t>(i)], rng);
    }
}

wg_biome classify_biome(float temp, float rain) noexcept {
    rain *= temp;
    if (temp < 0.1f) {
        return WG_BIOME_TUNDRA;
    }
    if (rain < 0.2f) {
        if (temp < 0.5f) {
            return WG_BIOME_TUNDRA;
        }
        if (temp < 0.95f) {
            return WG_BIOME_SAVANNA;
        }
        return WG_BIOME_DESERT;
    }
    if (rain > 0.5f && temp < 0.7f) {
        return WG_BIOME_SWAMPLAND;
    }
    if (temp < 0.5f) {
        return WG_BIOME_TAIGA;
    }
    if (temp < 0.97f) {
        if (rain < 0.35f) {
            return WG_BIOME_SHRUBLAND;
        }
        return WG_BIOME_FOREST;
    }
    if (rain < 0.45f) {
        return WG_BIOME_PLAINS;
    }
    if (rain < 0.9f) {
        return WG_BIOME_SEASONAL_FOREST;
    }
    return WG_BIOME_RAINFOREST;
}

void eval_climate_grid(const wg_generator& gen, int32_t world_x, int32_t world_z,
                       int width, int depth, wg_biome* out_biomes, float* out_temp, float* out_rain) noexcept {
    if (width <= 0 || depth <= 0) {
        return;
    }

    const size_t total = static_cast<size_t>(width) * static_cast<size_t>(depth);

    if (gen.dim == WG_DIM_NETHER) {
        for (size_t i = 0; i < total; ++i) {
            if (out_biomes) out_biomes[i] = WG_BIOME_HELL;
            if (out_temp)   out_temp[i]   = 1.0f;
            if (out_rain)   out_rain[i]   = 0.0f;
        }
        return;
    }

    std::array<double, WG_CHUNK_AREA * 3> stack_buf{};
    std::vector<double> heap_buf;
    double* buf = stack_buf.data();
    if (total > WG_CHUNK_AREA) {
        heap_buf.resize(total * 3);
        buf = heap_buf.data();
    }

    double* temp_raw   = buf;
    double* rain_raw   = buf + total;
    double* detail_raw = buf + total * 2;

    const double wx = static_cast<double>(world_x);
    const double wz = static_cast<double>(world_z);

    sample_octave_simplex(gen.temp_noise,   temp_raw,   wx, wz, width, depth, 0.025, 0.025, 0.25,               0.5);
    sample_octave_simplex(gen.rain_noise,   rain_raw,   wx, wz, width, depth, 0.05,  0.05,  1.0 / 3.0,          0.5);
    sample_octave_simplex(gen.detail_noise, detail_raw, wx, wz, width, depth, 0.25,  0.25,  0.5882352941176471, 0.5);

    for (int ix = 0; ix < width; ++ix) {
        for (int iz = 0; iz < depth; ++iz) {
            const size_t src = static_cast<size_t>(ix) * static_cast<size_t>(depth) + static_cast<size_t>(iz);
            const size_t dst = static_cast<size_t>(iz) * static_cast<size_t>(width) + static_cast<size_t>(ix);

            const double detail = detail_raw[src] * 1.1 + 0.5;

            double t = (temp_raw[src] * 0.15 + 0.7) * (1.0 - 0.01) + detail * 0.01;
            double r = (rain_raw[src] * 0.15 + 0.5) * (1.0 - 0.002) + detail * 0.002;
            t = 1.0 - (1.0 - t) * (1.0 - t);

            const float tf = static_cast<float>(clamp01(t));
            const float rf = static_cast<float>(clamp01(r));

            if (out_temp)   out_temp[dst]   = tf;
            if (out_rain)   out_rain[dst]   = rf;
            if (out_biomes) out_biomes[dst] = classify_biome(tf, rf);
        }
    }
}

} // namespace wg_internal

extern "C" {

bool wg_sample_climate(const wg_generator* gen, int32_t world_x, int32_t world_z, wg_climate_sample* out_sample) {
    if (!gen) {
        wg_internal::set_error("wg_sample_climate: gen pointer is null");
        return false;
    }
    if (!out_sample) {
        wg_internal::set_error("wg_sample_climate: out_sample pointer is null");
        return false;
    }
    if (gen->dim != WG_DIM_OVERWORLD && gen->dim != WG_DIM_NETHER) {
        wg_internal::set_error("wg_sample_climate: invalid dimension (%d)", static_cast<int>(gen->dim));
        return false;
    }

    wg_internal::clear_error();
    wg_internal::eval_climate_grid(*gen, world_x, world_z, 1, 1,
                                   &out_sample->biome, &out_sample->temperature, &out_sample->rainfall);
    return true;
}

bool wg_generate_biome_map(const wg_generator* gen, int32_t chunk_x, int32_t chunk_z,
                           uint8_t* out_biomes, float* out_temp, float* out_rain) {
    if (!gen) {
        wg_internal::set_error("wg_generate_biome_map: gen pointer is null");
        return false;
    }
    if (gen->dim != WG_DIM_OVERWORLD && gen->dim != WG_DIM_NETHER) {
        wg_internal::set_error("wg_generate_biome_map: invalid dimension (%d)", static_cast<int>(gen->dim));
        return false;
    }

    wg_internal::clear_error();
    std::array<wg_biome, WG_CHUNK_AREA> biomes_buf{};
    const int32_t world_x = static_cast<int32_t>(static_cast<uint32_t>(chunk_x) * static_cast<uint32_t>(WG_CHUNK_WIDTH));
    const int32_t world_z = static_cast<int32_t>(static_cast<uint32_t>(chunk_z) * static_cast<uint32_t>(WG_CHUNK_DEPTH));

    wg_internal::eval_climate_grid(*gen, world_x, world_z, WG_CHUNK_WIDTH, WG_CHUNK_DEPTH,
                                   out_biomes ? biomes_buf.data() : nullptr, out_temp, out_rain);

    if (out_biomes) {
        for (size_t i = 0; i < WG_CHUNK_AREA; ++i) {
            out_biomes[i] = static_cast<uint8_t>(biomes_buf[i]);
        }
    }
    return true;
}

const char* wg_biome_name(wg_biome biome) {
    switch (biome) {
        case WG_BIOME_RAINFOREST:      return "Rainforest";
        case WG_BIOME_SWAMPLAND:       return "Swampland";
        case WG_BIOME_SEASONAL_FOREST: return "Seasonal Forest";
        case WG_BIOME_FOREST:          return "Forest";
        case WG_BIOME_SAVANNA:         return "Savanna";
        case WG_BIOME_SHRUBLAND:       return "Shrubland";
        case WG_BIOME_TAIGA:           return "Taiga";
        case WG_BIOME_DESERT:          return "Desert";
        case WG_BIOME_PLAINS:          return "Plains";
        case WG_BIOME_ICE_DESERT:      return "Ice Desert";
        case WG_BIOME_TUNDRA:          return "Tundra";
        case WG_BIOME_HELL:            return "Hell";
        case WG_BIOME_COUNT:
        default:
            return "";
    }
}

wg_weather wg_biome_weather(wg_biome biome) {
    switch (biome) {
        case WG_BIOME_DESERT:
        case WG_BIOME_ICE_DESERT:
        case WG_BIOME_SAVANNA:
        case WG_BIOME_HELL:
            return WG_WEATHER_DRY;
        case WG_BIOME_TAIGA:
        case WG_BIOME_TUNDRA:
            return WG_WEATHER_SNOW;
        case WG_BIOME_RAINFOREST:
        case WG_BIOME_SWAMPLAND:
        case WG_BIOME_SEASONAL_FOREST:
        case WG_BIOME_FOREST:
        case WG_BIOME_SHRUBLAND:
        case WG_BIOME_PLAINS:
            return WG_WEATHER_RAIN;
        case WG_BIOME_COUNT:
        default:
            return WG_WEATHER_DRY;
    }
}

} // extern "C"
