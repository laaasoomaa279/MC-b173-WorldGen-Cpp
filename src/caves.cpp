#include "internal.hpp"

#include <algorithm>
#include <cstdint>

namespace wg_internal {

namespace {

inline constexpr float kPiF = 3.1415927f;
inline constexpr float kHalfPiF = 1.5707964f;

struct CaveParams {
    bool is_nether;
};

inline uint64_t chunk_cave_seed(int32_t nx, int32_t nz, int64_t rx, int64_t rz, int64_t world_seed) noexcept {
    const uint64_t term_x = static_cast<uint64_t>(static_cast<int64_t>(nx)) * static_cast<uint64_t>(rx);
    const uint64_t term_z = static_cast<uint64_t>(static_cast<int64_t>(nz)) * static_cast<uint64_t>(rz);
    return (term_x + term_z) ^ static_cast<uint64_t>(world_seed);
}

bool box_touches_water(const wg_chunk& chunk,
                       int32_t min_x,
                       int32_t max_x,
                       int32_t min_y,
                       int32_t max_y,
                       int32_t min_z,
                       int32_t max_z) noexcept {
    if (min_x >= max_x || min_y >= max_y || min_z >= max_z) {
        return false;
    }
    for (int32_t lx = min_x; lx < max_x; ++lx) {
        for (int32_t lz = min_z; lz < max_z; ++lz) {
            for (int32_t ly = max_y + 1; ly >= min_y - 1; --ly) {
                if (ly >= 0 && ly < WG_CHUNK_HEIGHT) {
                    if (is_water(chunk.blocks[block_idx(lx, ly, lz)])) {
                        return true;
                    }
                    if (ly != min_y - 1 && lx != min_x && lx != max_x - 1 &&
                        lz != min_z && lz != max_z - 1) {
                        ly = min_y;
                    }
                }
            }
        }
    }
    return false;
}

void carve_ellipsoid_slice(wg_chunk& chunk,
                           int32_t cx,
                           int32_t cz,
                           double x,
                           double y,
                           double z,
                           double horiz_radius,
                           double vert_radius,
                           int32_t min_x,
                           int32_t max_x,
                           int32_t min_y,
                           int32_t max_y,
                           int32_t min_z,
                           int32_t max_z,
                           bool is_nether) noexcept {
    const int64_t chunk_x0 = static_cast<int64_t>(cx) * 16;
    const int64_t chunk_z0 = static_cast<int64_t>(cz) * 16;

    for (int32_t lx = min_x; lx < max_x; ++lx) {
        const double nx_dist = (static_cast<double>(chunk_x0 + lx) + 0.5 - x) / horiz_radius;
        for (int32_t lz = min_z; lz < max_z; ++lz) {
            const double nz_dist = (static_cast<double>(chunk_z0 + lz) + 0.5 - z) / horiz_radius;
            if (nx_dist * nx_dist + nz_dist * nz_dist >= 1.0) {
                continue;
            }

            bool carved_grass = false;
            for (int32_t ly = max_y - 1; ly >= min_y; --ly) {
                const double ny_dist = (static_cast<double>(ly) + 0.5 - y) / vert_radius;
                if (ny_dist <= -0.7 || (nx_dist * nx_dist + ny_dist * ny_dist + nz_dist * nz_dist) >= 1.0) {
                    continue;
                }

                const size_t bidx = block_idx(lx, ly, lz);
                const uint8_t blk = chunk.blocks[bidx];

                if (is_nether) {
                    if (blk == id::kNetherrack || blk == id::kDirt || blk == id::kGrass) {
                        chunk.blocks[bidx] = id::kAir;
                    }
                } else {
                    if (blk == id::kGrass) {
                        carved_grass = true;
                    }
                    if (blk == id::kStone || blk == id::kDirt || blk == id::kGrass) {
                        if (ly < 10) {
                            chunk.blocks[bidx] = id::kLavaStill;
                        } else {
                            chunk.blocks[bidx] = id::kAir;
                            if (carved_grass && ly > 0) {
                                const size_t below_idx = block_idx(lx, ly - 1, lz);
                                if (chunk.blocks[below_idx] == id::kDirt) {
                                    chunk.blocks[below_idx] = id::kGrass;
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}

void carve_cave_node(int64_t node_seed,
                     int32_t cx,
                     int32_t cz,
                     wg_chunk& chunk,
                     double x,
                     double y,
                     double z,
                     float width,
                     float yaw,
                     float pitch,
                     int32_t step,
                     int32_t max_steps,
                     double y_scale,
                     const CaveParams& params) noexcept {
    const int64_t chunk_x0 = static_cast<int64_t>(cx) * 16;
    const int64_t chunk_z0 = static_cast<int64_t>(cz) * 16;
    const double chunk_center_x = static_cast<double>(chunk_x0 + 8);
    const double chunk_center_z = static_cast<double>(chunk_z0 + 8);

    float yaw_delta = 0.0f;
    float pitch_delta = 0.0f;
    wg_java_rng rng{};
    wg_rng_seed(&rng, node_seed);

    if (max_steps <= 0) {
        constexpr int32_t kRangeBlocks = 8 * 16 - 16;
        max_steps = kRangeBlocks - wg_rng_next_int_bound(&rng, kRangeBlocks / 4);
    }

    bool is_room = false;
    if (step == -1) {
        step = max_steps / 2;
        is_room = true;
    }

    const int32_t branch_step = wg_rng_next_int_bound(&rng, max_steps / 2) + max_steps / 4;
    const bool steep = (wg_rng_next_int_bound(&rng, 6) == 0);

    for (; step < max_steps; ++step) {
        const float phase = (static_cast<float>(step) * kPiF) / static_cast<float>(max_steps);
        const double horiz_radius = 1.5 + static_cast<double>(notch_sin(phase) * width);
        const double vert_radius = horiz_radius * y_scale;

        const float cos_pitch = notch_cos(pitch);
        const float sin_pitch = notch_sin(pitch);
        x += static_cast<double>(notch_cos(yaw) * cos_pitch);
        y += static_cast<double>(sin_pitch);
        z += static_cast<double>(notch_sin(yaw) * cos_pitch);

        pitch *= steep ? 0.92f : 0.7f;
        pitch += pitch_delta * 0.1f;
        yaw += yaw_delta * 0.1f;
        pitch_delta *= 0.9f;
        yaw_delta *= 0.75f;

        const float p1 = wg_rng_next_float(&rng);
        const float p2 = wg_rng_next_float(&rng);
        const float p3 = wg_rng_next_float(&rng);
        pitch_delta += (p1 - p2) * p3 * 2.0f;

        const float y1 = wg_rng_next_float(&rng);
        const float y2 = wg_rng_next_float(&rng);
        const float y3 = wg_rng_next_float(&rng);
        yaw_delta += (y1 - y2) * y3 * 4.0f;

        if (!is_room && step == branch_step && width > 1.0f) {
            const int64_t s1 = wg_rng_next_long(&rng);
            const float w1 = wg_rng_next_float(&rng) * 0.5f + 0.5f;
            carve_cave_node(s1, cx, cz, chunk, x, y, z, w1,
                            yaw - kHalfPiF, pitch / 3.0f, step, max_steps, 1.0, params);

            const int64_t s2 = wg_rng_next_long(&rng);
            const float w2 = wg_rng_next_float(&rng) * 0.5f + 0.5f;
            carve_cave_node(s2, cx, cz, chunk, x, y, z, w2,
                            yaw + kHalfPiF, pitch / 3.0f, step, max_steps, 1.0, params);
            return;
        }

        if (!is_room && wg_rng_next_int_bound(&rng, 4) == 0) {
            continue;
        }

        const double dx = x - chunk_center_x;
        const double dz = z - chunk_center_z;
        const double rem_steps = static_cast<double>(max_steps - step);
        const double max_dist = static_cast<double>(width + 2.0f + 16.0f);
        if ((dx * dx + dz * dz) - rem_steps * rem_steps > max_dist * max_dist) {
            return;
        }

        if (x < chunk_center_x - 16.0 - horiz_radius * 2.0 ||
            z < chunk_center_z - 16.0 - horiz_radius * 2.0 ||
            x > chunk_center_x + 16.0 + horiz_radius * 2.0 ||
            z > chunk_center_z + 16.0 + horiz_radius * 2.0) {
            continue;
        }

        const int64_t raw_min_x = static_cast<int64_t>(java_floor_double(x - horiz_radius)) - chunk_x0 - 1;
        const int64_t raw_max_x = static_cast<int64_t>(java_floor_double(x + horiz_radius)) - chunk_x0 + 1;
        const int64_t raw_min_y = static_cast<int64_t>(java_floor_double(y - vert_radius)) - 1;
        const int64_t raw_max_y = static_cast<int64_t>(java_floor_double(y + vert_radius)) + 1;
        const int64_t raw_min_z = static_cast<int64_t>(java_floor_double(z - horiz_radius)) - chunk_z0 - 1;
        const int64_t raw_max_z = static_cast<int64_t>(java_floor_double(z + horiz_radius)) - chunk_z0 + 1;

        const int32_t min_x = static_cast<int32_t>(std::clamp<int64_t>(raw_min_x, 0, 16));
        const int32_t max_x = static_cast<int32_t>(std::clamp<int64_t>(raw_max_x, 0, 16));
        const int32_t min_y = static_cast<int32_t>(std::clamp<int64_t>(raw_min_y, 1, 120));
        const int32_t max_y = static_cast<int32_t>(std::clamp<int64_t>(raw_max_y, 1, 120));
        const int32_t min_z = static_cast<int32_t>(std::clamp<int64_t>(raw_min_z, 0, 16));
        const int32_t max_z = static_cast<int32_t>(std::clamp<int64_t>(raw_max_z, 0, 16));

        if (!params.is_nether && box_touches_water(chunk, min_x, max_x, min_y, max_y, min_z, max_z)) {
            continue;
        }

        carve_ellipsoid_slice(chunk, cx, cz, x, y, z, horiz_radius, vert_radius,
                              min_x, max_x, min_y, max_y, min_z, max_z, params.is_nether);

        if (is_room) {
            break;
        }
    }
}

void carve_caves_impl(const wg_generator& gen,
                      int32_t cx,
                      int32_t cz,
                      wg_chunk& chunk,
                      const CaveParams& params) noexcept {
    constexpr int32_t kRange = 8;

    wg_java_rng base_rng{};
    wg_rng_seed(&base_rng, gen.seed);
    const int64_t rx = (wg_rng_next_long(&base_rng) / 2LL) * 2LL + 1LL;
    const int64_t rz = (wg_rng_next_long(&base_rng) / 2LL) * 2LL + 1LL;

    for (int32_t nx = cx - kRange; nx <= cx + kRange; ++nx) {
        for (int32_t nz = cz - kRange; nz <= cz + kRange; ++nz) {
            wg_java_rng chunk_rng{};
            wg_rng_seed(&chunk_rng, static_cast<int64_t>(chunk_cave_seed(nx, nz, rx, rz, gen.seed)));

            const int32_t max_attempts = params.is_nether ? 10 : 40;
            const int32_t chance = params.is_nether ? 5 : 15;

            const int32_t a1 = wg_rng_next_int_bound(&chunk_rng, max_attempts) + 1;
            const int32_t a2 = wg_rng_next_int_bound(&chunk_rng, a1) + 1;
            int32_t attempts = wg_rng_next_int_bound(&chunk_rng, a2);
            if (wg_rng_next_int_bound(&chunk_rng, chance) != 0) {
                attempts = 0;
            }

            for (int32_t i = 0; i < attempts; ++i) {
                const int64_t base_wx = static_cast<int64_t>(nx) * 16;
                const int64_t base_wz = static_cast<int64_t>(nz) * 16;

                const double start_x = static_cast<double>(base_wx + wg_rng_next_int_bound(&chunk_rng, 16));
                int32_t start_y_i = 0;
                if (params.is_nether) {
                    start_y_i = wg_rng_next_int_bound(&chunk_rng, 120) + 8;
                } else {
                    const int32_t yb = wg_rng_next_int_bound(&chunk_rng, 120) + 8;
                    start_y_i = wg_rng_next_int_bound(&chunk_rng, yb);
                }
                const double start_y = static_cast<double>(start_y_i);
                const double start_z = static_cast<double>(base_wz + wg_rng_next_int_bound(&chunk_rng, 16));

                int32_t tunnels = 1;
                if (wg_rng_next_int_bound(&chunk_rng, 4) == 0) {
                    const int64_t room_seed = wg_rng_next_long(&chunk_rng);
                    const float room_width = 1.0f + wg_rng_next_float(&chunk_rng) * 6.0f;
                    carve_cave_node(room_seed, cx, cz, chunk, start_x, start_y, start_z,
                                    room_width, 0.0f, 0.0f, -1, -1, 0.5, params);
                    tunnels += wg_rng_next_int_bound(&chunk_rng, 4);
                }

                for (int32_t t = 0; t < tunnels; ++t) {
                    const float yaw = wg_rng_next_float(&chunk_rng) * kPiF * 2.0f;
                    const float pitch = ((wg_rng_next_float(&chunk_rng) - 0.5f) * 2.0f) / 8.0f;
                    const float w_a = wg_rng_next_float(&chunk_rng) * 2.0f;
                    const float w_b = wg_rng_next_float(&chunk_rng);
                    const float width = params.is_nether ? ((w_a + w_b) * 2.0f) : (w_a + w_b);
                    const int64_t tunnel_seed = wg_rng_next_long(&chunk_rng);

                    carve_cave_node(tunnel_seed, cx, cz, chunk, start_x, start_y, start_z,
                                    width, yaw, pitch, 0, 0, 1.0, params);
                }
            }
        }
    }
}

} // namespace

void carve_overworld_caves(const wg_generator& gen, int32_t cx, int32_t cz, wg_chunk& chunk) noexcept {
    carve_caves_impl(gen, cx, cz, chunk, CaveParams{false});
}

void carve_nether_caves(const wg_generator& gen, int32_t cx, int32_t cz, wg_chunk& chunk) noexcept {
    carve_caves_impl(gen, cx, cz, chunk, CaveParams{true});
}

} // namespace wg_internal
