#include "internal.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>

namespace wg_internal {

namespace {

inline constexpr double kPi = 3.14159265358979323846;

inline int32_t floor_div16(int32_t w) noexcept { return (w >= 0) ? (w / 16) : ((w - 15) / 16); }
inline int32_t mod16(int32_t w) noexcept {
    const int32_t r = w % 16;
    return (r < 0) ? (r + 16) : r;
}

inline int32_t wrap_mul(int32_t c, uint32_t k) noexcept {
    return static_cast<int32_t>(static_cast<uint32_t>(c) * k);
}

inline uint64_t chunk_surface_seed(int32_t cx, int32_t cz) noexcept {
    const uint64_t ux = static_cast<uint64_t>(static_cast<int64_t>(cx));
    const uint64_t uz = static_cast<uint64_t>(static_cast<int64_t>(cz));
    return ux * 341873128712ULL + uz * 132897987541ULL;
}

inline double blend_density(double min_v, double max_v, double main_v) noexcept {
    const double d9 = min_v / 512.0;
    const double d10 = max_v / 512.0;
    const double d11 = (main_v / 10.0 + 1.0) / 2.0;
    if (d11 < 0.0) return d9;
    if (d11 > 1.0) return d10;
    return d9 + (d10 - d9) * d11;
}

void compute_overworld_density(const wg_generator& gen, int32_t cx, int32_t cz,
                               const wg_chunk& chunk, double* out_density) noexcept {
    double scale_arr[25]{}, depth_arr[25]{}, main_arr[425]{}, min_arr[425]{}, max_arr[425]{};
    const int32_t x_off_i = wrap_mul(cx, 4u), z_off_i = wrap_mul(cz, 4u);
    const double x_off = static_cast<double>(cx) * 4.0, z_off = static_cast<double>(cz) * 4.0;

    sample_perlin_2d(gen.scale_noise, scale_arr, x_off_i, z_off_i, 5, 5, 1.121, 1.121);
    sample_perlin_2d(gen.depth_noise, depth_arr, x_off_i, z_off_i, 5, 5, 200.0, 200.0);
    sample_perlin_3d(gen.main_noise, main_arr, x_off, 0.0, z_off, 5, 17, 5,
                     684.412 / 80.0, 684.412 / 160.0, 684.412 / 80.0);
    sample_perlin_3d(gen.min_limit_noise, min_arr, x_off, 0.0, z_off, 5, 17, 5, 684.412, 684.412, 684.412);
    sample_perlin_3d(gen.max_limit_noise, max_arr, x_off, 0.0, z_off, 5, 17, 5, 684.412, 684.412, 684.412);

    for (int ix = 0; ix < 5; ++ix) {
        const int sx = ix * 3 + 1;
        for (int iz = 0; iz < 5; ++iz) {
            const int sz = iz * 3 + 1;
            const size_t cidx = height_idx(sx, sz);
            double d4 = 1.0 - static_cast<double>(chunk.temperature[cidx] * chunk.rainfall[cidx]);
            d4 *= d4;
            d4 *= d4;
            d4 = std::max(0.0, 1.0 - d4);

            const size_t idx2d = static_cast<size_t>(ix * 5 + iz);
            double scale = std::min(1.0, (scale_arr[idx2d] + 256.0) / 512.0 * d4);
            double depth = depth_arr[idx2d] / 8000.0;
            if (depth < 0.0) depth = -depth * 0.3;
            depth = depth * 3.0 - 2.0;
            if (depth < 0.0) {
                depth = std::max(-1.0, depth / 2.0) / 2.8;
                scale = 0.0;
            } else {
                depth = std::min(1.0, depth) / 8.0;
            }
            if (scale < 0.0) scale = 0.0;
            scale += 0.5;
            const double d7 = 8.5 + (depth * 17.0 / 2.0) * 4.0;

            for (int iy = 0; iy < 17; ++iy) {
                const size_t idx3d = static_cast<size_t>((ix * 5 + iz) * 17 + iy);
                double d8 = (static_cast<double>(iy) - d7) * 12.0 / scale;
                if (d8 < 0.0) d8 *= 4.0;

                double d12 = blend_density(min_arr[idx3d], max_arr[idx3d], main_arr[idx3d]) - d8;
                if (iy > 13) {
                    const double d13 = static_cast<double>(iy - 13) / 3.0;
                    d12 = d12 * (1.0 - d13) + -10.0 * d13;
                }
                out_density[idx3d] = d12;
            }
        }
    }
}

void compute_nether_density(const wg_generator& gen, int32_t cx, int32_t cz, double* out_density) noexcept {
    double scale_arr[25]{}, depth_arr[25]{}, main_arr[425]{}, min_arr[425]{}, max_arr[425]{};
    const int32_t x_off_i = wrap_mul(cx, 4u), z_off_i = wrap_mul(cz, 4u);
    const double x_off = static_cast<double>(cx) * 4.0, z_off = static_cast<double>(cz) * 4.0;

    sample_perlin_2d(gen.nether_scale, scale_arr, x_off_i, z_off_i, 5, 5, 1.0, 1.0);
    sample_perlin_2d(gen.nether_depth, depth_arr, x_off_i, z_off_i, 5, 5, 100.0, 100.0);
    sample_perlin_3d(gen.nether_main, main_arr, x_off, 0.0, z_off, 5, 17, 5,
                     684.412 / 80.0, 2053.236 / 60.0, 684.412 / 80.0);
    sample_perlin_3d(gen.nether_min_limit, min_arr, x_off, 0.0, z_off, 5, 17, 5, 684.412, 2053.236, 684.412);
    sample_perlin_3d(gen.nether_max_limit, max_arr, x_off, 0.0, z_off, 5, 17, 5, 684.412, 2053.236, 684.412);

    double y_offset[17]{};
    for (int iy = 0; iy < 17; ++iy) {
        y_offset[iy] = std::cos(static_cast<double>(iy) * kPi * 6.0 / 17.0) * 2.0;
        double d2 = static_cast<double>((iy > 8) ? (16 - iy) : iy);
        if (d2 < 4.0) {
            d2 = 4.0 - d2;
            y_offset[iy] -= d2 * d2 * d2 * 10.0;
        }
    }

    for (int ix = 0; ix < 5; ++ix) {
        for (int iz = 0; iz < 5; ++iz) {
            for (int iy = 0; iy < 17; ++iy) {
                const size_t idx3d = static_cast<size_t>((ix * 5 + iz) * 17 + iy);
                double d8 = blend_density(min_arr[idx3d], max_arr[idx3d], main_arr[idx3d]) - y_offset[iy];
                if (iy > 13) {
                    const double d9 = static_cast<double>(iy - 13) / 3.0;
                    d8 = d8 * (1.0 - d9) + -10.0 * d9;
                }
                out_density[idx3d] = d8;
            }
        }
    }
}

void interpolate_density_to_blocks(const double* density, int32_t liquid_level,
                                   uint8_t solid_id, uint8_t liquid_id, wg_chunk& chunk) noexcept {
    for (int j1 = 0; j1 < 4; ++j1) {
        for (int k1 = 0; k1 < 4; ++k1) {
            for (int l1 = 0; l1 < 16; ++l1) {
                const size_t i00 = static_cast<size_t>(((j1 + 0) * 5 + (k1 + 0)) * 17 + l1);
                const size_t i01 = static_cast<size_t>(((j1 + 0) * 5 + (k1 + 1)) * 17 + l1);
                const size_t i10 = static_cast<size_t>(((j1 + 1) * 5 + (k1 + 0)) * 17 + l1);
                const size_t i11 = static_cast<size_t>(((j1 + 1) * 5 + (k1 + 1)) * 17 + l1);

                double d1 = density[i00], d2 = density[i01], d3 = density[i10], d4 = density[i11];
                const double d5 = (density[i00 + 1] - d1) * 0.125;
                const double d6 = (density[i01 + 1] - d2) * 0.125;
                const double d7 = (density[i10 + 1] - d3) * 0.125;
                const double d8 = (density[i11 + 1] - d4) * 0.125;

                for (int i2 = 0; i2 < 8; ++i2) {
                    const int y = l1 * 8 + i2;
                    double d10 = d1, d11 = d2;
                    const double d12 = (d3 - d1) * 0.25, d13 = (d4 - d2) * 0.25;

                    for (int j2 = 0; j2 < 4; ++j2) {
                        const int x = j1 * 4 + j2;
                        double d15 = d10;
                        const double d16 = (d11 - d10) * 0.25;
                        for (int k2 = 0; k2 < 4; ++k2) {
                            const int z = k1 * 4 + k2;
                            uint8_t blk = id::kAir;
                            if (d15 > 0.0) {
                                blk = solid_id;
                            } else if (y < liquid_level) {
                                blk = liquid_id;
                            }
                            chunk.blocks[block_idx(x, y, z)] = blk;
                            d15 += d16;
                        }
                        d10 += d12;
                        d11 += d13;
                    }
                    d1 += d5;
                    d2 += d6;
                    d3 += d7;
                    d4 += d8;
                }
            }
        }
    }
}

void sample_surface_noises(const OctavePerlin& beach_gen, const OctavePerlin& depth_gen,
                           int32_t cx, int32_t cz,
                           double* out_a, double* out_b, double* out_depth) noexcept {
    const int32_t wx_i = wrap_mul(cx, 16u), wz_i = wrap_mul(cz, 16u);
    const double wx_d = static_cast<double>(cx) * 16.0, wz_d = static_cast<double>(cz) * 16.0;
    sample_perlin_2d(beach_gen, out_a, wx_i, wz_i, 16, 16, 0.03125, 0.03125);
    sample_perlin_3d(beach_gen, out_b, wx_d, 109.0134, wz_d, 16, 1, 16, 0.03125, 1.0, 0.03125);
    sample_perlin_2d(depth_gen, out_depth, wx_i, wz_i, 16, 16, 0.0625, 0.0625);
}

void replace_overworld_surface(const wg_generator& gen, int32_t cx, int32_t cz, wg_chunk& chunk) noexcept {
    wg_java_rng rng{};
    wg_rng_seed(&rng, static_cast<int64_t>(chunk_surface_seed(cx, cz)));

    double sand_noise[WG_CHUNK_AREA]{}, gravel_noise[WG_CHUNK_AREA]{}, stone_noise[WG_CHUNK_AREA]{};
    sample_surface_noises(gen.sand_gravel_noise, gen.stone_noise, cx, cz, sand_noise, gravel_noise, stone_noise);

    for (int z = 0; z < 16; ++z) {
        for (int x = 0; x < 16; ++x) {
            const wg_biome biome = static_cast<wg_biome>(chunk.biome_ids[height_idx(x, z)]);
            const size_t nidx = static_cast<size_t>(x * 16 + z);
            const bool is_desert = (biome == WG_BIOME_DESERT || biome == WG_BIOME_ICE_DESERT);

            const bool sand_beach = (sand_noise[nidx] + wg_rng_next_double(&rng) * 0.2) > 0.0;
            const bool gravel_beach = (gravel_noise[nidx] + wg_rng_next_double(&rng) * 0.2) > 3.0;
            const int32_t stone_depth = java_double_to_int32(
                stone_noise[nidx] / 3.0 + 3.0 + wg_rng_next_double(&rng) * 0.25);

            int32_t remaining = -1;
            uint8_t top_blk = is_desert ? id::kSand : id::kGrass;
            uint8_t filler_blk = is_desert ? id::kSand : id::kDirt;

            for (int y = 127; y >= 0; --y) {
                const size_t bidx = block_idx(x, y, z);
                if (y <= wg_rng_next_int_bound(&rng, 5)) {
                    chunk.blocks[bidx] = id::kBedrock;
                    continue;
                }

                const uint8_t cur = chunk.blocks[bidx];
                if (cur == id::kAir) {
                    remaining = -1;
                } else if (cur == id::kStone) {
                    if (remaining == -1) {
                        if (stone_depth <= 0) {
                            top_blk = id::kAir;
                            filler_blk = id::kStone;
                        } else if (y >= WG_SEA_LEVEL - 4 && y <= WG_SEA_LEVEL + 1) {
                            top_blk = is_desert ? id::kSand : id::kGrass;
                            filler_blk = is_desert ? id::kSand : id::kDirt;
                            if (gravel_beach) { top_blk = id::kAir; filler_blk = id::kGravel; }
                            if (sand_beach) { top_blk = id::kSand; filler_blk = id::kSand; }
                        }
                        if (y < WG_SEA_LEVEL && top_blk == id::kAir) {
                            top_blk = id::kWaterStill;
                        }
                        remaining = stone_depth;
                        chunk.blocks[bidx] = (y >= WG_SEA_LEVEL - 1) ? top_blk : filler_blk;
                    } else if (remaining > 0) {
                        --remaining;
                        chunk.blocks[bidx] = filler_blk;
                        if (remaining == 0 && filler_blk == id::kSand) {
                            remaining = wg_rng_next_int_bound(&rng, 4);
                            filler_blk = id::kSandstone;
                        }
                    }
                }
            }
        }
    }
}

void replace_nether_surface(const wg_generator& gen, int32_t cx, int32_t cz, wg_chunk& chunk) noexcept {
    wg_java_rng rng{};
    wg_rng_seed(&rng, static_cast<int64_t>(chunk_surface_seed(cx, cz)));

    double soul_noise[WG_CHUNK_AREA]{}, gravel_noise[WG_CHUNK_AREA]{}, rack_noise[WG_CHUNK_AREA]{};
    sample_surface_noises(gen.nether_soul_gravel, gen.nether_netherrack, cx, cz,
                          soul_noise, gravel_noise, rack_noise);

    for (int z = 0; z < 16; ++z) {
        for (int x = 0; x < 16; ++x) {
            const size_t nidx = static_cast<size_t>(x * 16 + z);
            const bool use_soulsand = (soul_noise[nidx] + wg_rng_next_double(&rng) * 0.2) > 0.0;
            const bool use_gravel = (gravel_noise[nidx] + wg_rng_next_double(&rng) * 0.2) > 0.0;
            const int32_t depth = java_double_to_int32(
                rack_noise[nidx] / 3.0 + 3.0 + wg_rng_next_double(&rng) * 0.25);

            int32_t remaining = -1;
            uint8_t top_blk = id::kNetherrack;
            uint8_t filler_blk = id::kNetherrack;

            for (int y = 127; y >= 0; --y) {
                const size_t bidx = block_idx(x, y, z);
                if (y >= 127 - wg_rng_next_int_bound(&rng, 5) || y <= wg_rng_next_int_bound(&rng, 5)) {
                    chunk.blocks[bidx] = id::kBedrock;
                    continue;
                }

                const uint8_t cur = chunk.blocks[bidx];
                if (cur == id::kAir) {
                    remaining = -1;
                } else if (cur == id::kNetherrack) {
                    if (remaining == -1) {
                        if (depth <= 0) {
                            top_blk = id::kAir;
                            filler_blk = id::kNetherrack;
                        } else if (y >= 60 && y <= 65) {
                            top_blk = id::kNetherrack;
                            filler_blk = id::kNetherrack;
                            if (use_gravel) { top_blk = id::kGravel; filler_blk = id::kNetherrack; }
                            if (use_soulsand) { top_blk = id::kSoulSand; filler_blk = id::kSoulSand; }
                        }
                        if (y < 64 && top_blk == id::kAir) {
                            top_blk = id::kLavaStill;
                        }
                        remaining = depth;
                        chunk.blocks[bidx] = (y >= 63) ? top_blk : filler_blk;
                    } else if (remaining > 0) {
                        --remaining;
                        chunk.blocks[bidx] = filler_blk;
                    }
                }
            }
        }
    }
}

void find_top_block(const wg_chunk& chunk, int32_t lx, int32_t lz, int32_t& out_y, uint8_t& out_blk) noexcept {
    for (int32_t y = 127; y >= 0; --y) {
        const uint8_t blk = chunk.blocks[block_idx(lx, y, lz)];
        if (blk != id::kAir) {
            out_y = y;
            out_blk = blk;
            return;
        }
    }
    out_y = -1;
    out_blk = id::kAir;
}

} // namespace

void generate_overworld_base(const wg_generator& gen, int32_t cx, int32_t cz, wg_chunk& chunk) noexcept {
    chunk.chunk_x = cx;
    chunk.chunk_z = cz;
    std::memset(chunk.blocks, 0, sizeof(chunk.blocks));
    std::memset(chunk.metadata, 0, sizeof(chunk.metadata));

    wg_biome biomes[WG_CHUNK_AREA]{};
    eval_climate_grid(gen, wrap_mul(cx, 16u), wrap_mul(cz, 16u), 16, 16, biomes, chunk.temperature, chunk.rainfall);
    for (size_t i = 0; i < WG_CHUNK_AREA; ++i) {
        chunk.biome_ids[i] = static_cast<uint8_t>(biomes[i]);
    }

    double density[425]{};
    compute_overworld_density(gen, cx, cz, chunk, density);
    interpolate_density_to_blocks(density, WG_SEA_LEVEL, id::kStone, id::kWaterStill, chunk);
    replace_overworld_surface(gen, cx, cz, chunk);
}

void generate_nether_base(const wg_generator& gen, int32_t cx, int32_t cz, wg_chunk& chunk) noexcept {
    chunk.chunk_x = cx;
    chunk.chunk_z = cz;
    std::memset(chunk.blocks, 0, sizeof(chunk.blocks));
    std::memset(chunk.metadata, 0, sizeof(chunk.metadata));
    std::memset(chunk.biome_ids, static_cast<uint8_t>(WG_BIOME_HELL), sizeof(chunk.biome_ids));
    std::fill_n(chunk.temperature, WG_CHUNK_AREA, 1.0f);
    std::fill_n(chunk.rainfall, WG_CHUNK_AREA, 0.0f);

    double density[425]{};
    compute_nether_density(gen, cx, cz, density);
    interpolate_density_to_blocks(density, WG_NETHER_LAVA_LEVEL, id::kNetherrack, id::kLavaStill, chunk);
    replace_nether_surface(gen, cx, cz, chunk);
}

} // namespace wg_internal

extern "C" void wg_recompute_heightmap(wg_chunk* chunk) {
    if (!chunk) {
        return;
    }
    for (int z = 0; z < WG_CHUNK_DEPTH; ++z) {
        for (int x = 0; x < WG_CHUNK_WIDTH; ++x) {
            uint8_t height = 0;
            for (int y = WG_CHUNK_HEIGHT - 1; y >= 0; --y) {
                if (chunk->blocks[wg_internal::block_idx(x, y, z)] != wg_internal::id::kAir) {
                    height = static_cast<uint8_t>(std::min(127, y + 1));
                    break;
                }
            }
            chunk->heightmap[wg_internal::height_idx(x, z)] = height;
        }
    }
}

extern "C" bool wg_find_spawn(const wg_generator* gen, int32_t* out_x, int32_t* out_y, int32_t* out_z) {
    if (!gen || !out_x || !out_y || !out_z) {
        wg_internal::set_error("wg_find_spawn: null argument");
        return false;
    }
    if (gen->dim != WG_DIM_OVERWORLD) {
        wg_internal::set_error("wg_find_spawn: spawn search is only supported for Overworld");
        return false;
    }

    auto cached_chunk = std::make_unique<wg_chunk>();
    bool has_cache = false;
    int32_t cached_cx = 0, cached_cz = 0;

    auto ensure_chunk = [&](int32_t cx, int32_t cz) {
        if (!has_cache || cx != cached_cx || cz != cached_cz) {
            wg_internal::generate_overworld_base(*gen, cx, cz, *cached_chunk);
            wg_internal::carve_overworld_caves(*gen, cx, cz, *cached_chunk);
            cached_cx = cx;
            cached_cz = cz;
            has_cache = true;
        }
    };

    wg_java_rng rng{};
    wg_rng_seed(&rng, gen->seed);
    int32_t wx = 0, wz = 0;

    for (int32_t attempt = 0; attempt < 1000; ++attempt) {
        ensure_chunk(wg_internal::floor_div16(wx), wg_internal::floor_div16(wz));

        int32_t top_y = -1;
        uint8_t top_blk = wg_internal::id::kAir;
        wg_internal::find_top_block(*cached_chunk, wg_internal::mod16(wx), wg_internal::mod16(wz), top_y, top_blk);
        if (top_y >= WG_SEA_LEVEL && top_blk == wg_internal::id::kSand) {
            *out_x = wx;
            *out_y = std::min(127, top_y + 1);
            *out_z = wz;
            wg_internal::clear_error();
            return true;
        }

        const int32_t dx1 = wg_rng_next_int_bound(&rng, 64), dx2 = wg_rng_next_int_bound(&rng, 64);
        const int32_t dz1 = wg_rng_next_int_bound(&rng, 64), dz2 = wg_rng_next_int_bound(&rng, 64);
        wx += dx1 - dx2;
        wz += dz1 - dz2;
    }

    ensure_chunk(0, 0);
    int32_t fallback_y = -1;
    uint8_t fallback_blk = wg_internal::id::kAir;
    wg_internal::find_top_block(*cached_chunk, 0, 0, fallback_y, fallback_blk);
    *out_x = 0;
    *out_y = (fallback_y >= 0) ? std::min(127, fallback_y + 1) : WG_SEA_LEVEL;
    *out_z = 0;
    wg_internal::clear_error();
    return true;
}
