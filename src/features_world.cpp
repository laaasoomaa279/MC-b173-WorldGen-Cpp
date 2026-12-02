#include "internal.hpp"

namespace wg_internal {

namespace {

inline constexpr size_t lake_idx(int lx, int lz, int ly) noexcept {
    return static_cast<size_t>((lx * 16 + lz) * 8 + ly);
}

/**
 * Returns true if the cell at (lx, lz, ly) is NOT carved itself but borders at least one
 * carved cell among its 6 cardinal neighbors inside the 16x16x8 lake bounding box.
 */
bool is_lake_perimeter(const bool (&carved)[16 * 16 * 8], int lx, int lz, int ly) noexcept {
    if (carved[lake_idx(lx, lz, ly)]) {
        return false;
    }
    return (lx < 15 && carved[lake_idx(lx + 1, lz, ly)]) ||
           (lx > 0  && carved[lake_idx(lx - 1, lz, ly)]) ||
           (lz < 15 && carved[lake_idx(lx, lz + 1, ly)]) ||
           (lz > 0  && carved[lake_idx(lx, lz - 1, ly)]) ||
           (ly < 7  && carved[lake_idx(lx, lz, ly + 1)]) ||
           (ly > 0  && carved[lake_idx(lx, lz, ly - 1)]);
}

/**
 * Checks whether column (wx, wz) has unobstructed sky access above wy.
 */
bool has_sky_access(const ChunkWindowView& view, int32_t wx, int32_t wy, int32_t wz) noexcept {
    for (int32_t sy = wy + 1; sy < WG_CHUNK_HEIGHT; ++sy) {
        if (is_solid_opaque(view.get_block(wx, sy, wz))) {
            return false;
        }
    }
    return true;
}

/**
 * Shared sinuous ellipsoid carver/replacer used identically by both WorldGenMinable and WorldGenClay.
 * Replaces occurrences of target_id with replace_id along a modulated 3D curve of length count.
 */
bool gen_ellipsoid_vein(const ChunkWindowView& view,
                        wg_java_rng& rng,
                        int32_t x,
                        int32_t y,
                        int32_t z,
                        uint8_t target_id,
                        uint8_t replace_id,
                        int count) noexcept {
    if (count <= 0) {
        return false;
    }

    static constexpr float kPi = 3.141593f;
    const float angle = wg_rng_next_float(&rng) * kPi;
    const float fcount = static_cast<float>(count);
    const float sin_a = (notch_sin(angle) * fcount) / 8.0f;
    const float cos_a = (notch_cos(angle) * fcount) / 8.0f;

    const double x1 = static_cast<double>(static_cast<float>(x + 8) + sin_a);
    const double x2 = static_cast<double>(static_cast<float>(x + 8) - sin_a);
    const double z1 = static_cast<double>(static_cast<float>(z + 8) + cos_a);
    const double z2 = static_cast<double>(static_cast<float>(z + 8) - cos_a);

    const double y1 = static_cast<double>(y + wg_rng_next_int_bound(&rng, 3) + 2);
    const double y2 = static_cast<double>(y + wg_rng_next_int_bound(&rng, 3) + 2);

    const double dcount = static_cast<double>(count);

    for (int step = 0; step <= count; ++step) {
        const double t = static_cast<double>(step) / dcount;
        const double cx = x1 + (x2 - x1) * t;
        const double cy = y1 + (y2 - y1) * t;
        const double cz = z1 + (z2 - z1) * t;

        const double rand_scale = (wg_rng_next_double(&rng) * dcount) / 16.0;
        const float wave = notch_sin((static_cast<float>(step) * kPi) / fcount) + 1.0f;
        const double diam_xz = static_cast<double>(wave) * rand_scale + 1.0;
        const double diam_y  = diam_xz;

        const double half_xz = diam_xz / 2.0;
        const double half_y  = diam_y / 2.0;

        const int32_t min_x = java_floor_double(cx - half_xz);
        const int32_t min_y = java_floor_double(cy - half_y);
        const int32_t min_z = java_floor_double(cz - half_xz);
        const int32_t max_x = java_floor_double(cx + half_xz);
        const int32_t max_y = java_floor_double(cy + half_y);
        const int32_t max_z = java_floor_double(cz + half_xz);

        for (int32_t px = min_x; px <= max_x; ++px) {
            const double nx = (static_cast<double>(px) + 0.5 - cx) / half_xz;
            const double nx2 = nx * nx;
            if (nx2 >= 1.0) {
                continue;
            }
            for (int32_t py = min_y; py <= max_y; ++py) {
                const double ny = (static_cast<double>(py) + 0.5 - cy) / half_y;
                const double nxy2 = nx2 + ny * ny;
                if (nxy2 >= 1.0) {
                    continue;
                }
                for (int32_t pz = min_z; pz <= max_z; ++pz) {
                    const double nz = (static_cast<double>(pz) + 0.5 - cz) / half_xz;
                    if (nxy2 + nz * nz < 1.0 && view.get_block(px, py, pz) == target_id) {
                        view.set_block(px, py, pz, replace_id, 0);
                    }
                }
            }
        }
    }

    return true;
}

} // namespace

bool gen_lake(const ChunkWindowView& view,
              wg_java_rng& rng,
              int32_t x,
              int32_t y,
              int32_t z,
              uint8_t liquid_id) noexcept {
    x -= 8;
    z -= 8;

    while (y > 5 && view.get_block(x + 8, y, z + 8) == id::kAir) {
        --y;
    }
    if (y <= 4) {
        return false;
    }
    y -= 4;

    bool carved[16 * 16 * 8]{};
    const int32_t blob_count = wg_rng_next_int_bound(&rng, 4) + 4;

    for (int32_t b = 0; b < blob_count; ++b) {
        const double sx = wg_rng_next_double(&rng) * 6.0 + 3.0;
        const double sy = wg_rng_next_double(&rng) * 4.0 + 2.0;
        const double sz = wg_rng_next_double(&rng) * 6.0 + 3.0;

        const double cx = wg_rng_next_double(&rng) * (16.0 - sx - 2.0) + 1.0 + sx / 2.0;
        const double cy = wg_rng_next_double(&rng) * (8.0 - sy - 4.0) + 2.0 + sy / 2.0;
        const double cz = wg_rng_next_double(&rng) * (16.0 - sz - 2.0) + 1.0 + sz / 2.0;

        const double rx = sx / 2.0;
        const double ry = sy / 2.0;
        const double rz = sz / 2.0;

        for (int lx = 1; lx < 15; ++lx) {
            const double dx = (static_cast<double>(lx) - cx) / rx;
            const double dx2 = dx * dx;
            for (int lz = 1; lz < 15; ++lz) {
                const double dz = (static_cast<double>(lz) - cz) / rz;
                const double dxz2 = dx2 + dz * dz;
                for (int ly = 1; ly < 7; ++ly) {
                    const double dy = (static_cast<double>(ly) - cy) / ry;
                    if (dxz2 + dy * dy < 1.0) {
                        carved[lake_idx(lx, lz, ly)] = true;
                    }
                }
            }
        }
    }

    // Verify lake containment: upper rim cannot touch fluids, lower basin must sit inside solid blocks or same liquid.
    for (int lx = 0; lx < 16; ++lx) {
        for (int lz = 0; lz < 16; ++lz) {
            for (int ly = 0; ly < 8; ++ly) {
                if (!is_lake_perimeter(carved, lx, lz, ly)) {
                    continue;
                }
                const uint8_t blk = view.get_block(x + lx, y + ly, z + lz);
                if (ly >= 4 && is_liquid(blk)) {
                    return false;
                }
                if (ly < 4 && !is_solid_opaque(blk) && blk != liquid_id) {
                    return false;
                }
            }
        }
    }

    // Carve upper air pocket and fill lower basin with liquid.
    for (int lx = 0; lx < 16; ++lx) {
        for (int lz = 0; lz < 16; ++lz) {
            for (int ly = 0; ly < 8; ++ly) {
                if (carved[lake_idx(lx, lz, ly)]) {
                    view.set_block(x + lx, y + ly, z + lz, (ly < 4) ? liquid_id : id::kAir, 0);
                }
            }
        }
    }

    // Convert exposed dirt directly below carved upper-bowl cells to grass when open to the sky.
    for (int lx = 0; lx < 16; ++lx) {
        for (int lz = 0; lz < 16; ++lz) {
            for (int ly = 4; ly < 8; ++ly) {
                if (carved[lake_idx(lx, lz, ly)] &&
                    view.get_block(x + lx, y + ly - 1, z + lz) == id::kDirt &&
                    has_sky_access(view, x + lx, y + ly, z + lz)) {
                    view.set_block(x + lx, y + ly - 1, z + lz, id::kGrass, 0);
                }
            }
        }
    }

    // Line lava lakes with stone around the perimeter (full basin and 50% of upper rim).
    if (liquid_id == id::kLavaStill) {
        for (int lx = 0; lx < 16; ++lx) {
            for (int lz = 0; lz < 16; ++lz) {
                for (int ly = 0; ly < 8; ++ly) {
                    if (is_lake_perimeter(carved, lx, lz, ly) &&
                        (ly < 4 || wg_rng_next_int_bound(&rng, 2) == 0) &&
                        is_solid_opaque(view.get_block(x + lx, y + ly, z + lz))) {
                        view.set_block(x + lx, y + ly, z + lz, id::kStone, 0);
                    }
                }
            }
        }
    }

    // Freeze exposed water surface at y + 3 in cold columns (temperature < 0.5f).
    if (liquid_id == id::kWaterStill) {
        for (int lx = 0; lx < 16; ++lx) {
            for (int lz = 0; lz < 16; ++lz) {
                const int32_t wx = x + lx;
                const int32_t wz = z + lz;
                if (view.get_block(wx, y + 3, wz) == id::kWaterStill &&
                    view.get_block(wx, y + 4, wz) == id::kAir) {
                    int clx = 0;
                    int clz = 0;
                    const wg_chunk* c = view.resolve(wx, wz, clx, clz);
                    if (c && c->temperature[height_idx(clx, clz)] < 0.5f) {
                        view.set_block(wx, y + 3, wz, id::kIce, 0);
                    }
                }
            }
        }
    }

    return true;
}

bool gen_minable(const ChunkWindowView& view,
                 wg_java_rng& rng,
                 int32_t x,
                 int32_t y,
                 int32_t z,
                 uint8_t ore_id,
                 int count) noexcept {
    return gen_ellipsoid_vein(view, rng, x, y, z, id::kStone, ore_id, count);
}

bool gen_clay(const ChunkWindowView& view,
              wg_java_rng& rng,
              int32_t x,
              int32_t y,
              int32_t z,
              int count) noexcept {
    if (!is_water(view.get_block(x, y, z))) {
        return false;
    }
    return gen_ellipsoid_vein(view, rng, x, y, z, id::kSand, id::kClay, count);
}

bool gen_nether_glowstone(const ChunkWindowView& view,
                          wg_java_rng& rng,
                          int32_t x,
                          int32_t y,
                          int32_t z) noexcept {
    if (view.get_block(x, y, z) != id::kAir) {
        return false;
    }
    if (view.get_block(x, y + 1, z) != id::kNetherrack) {
        return false;
    }

    view.set_block(x, y, z, id::kGlowstone, 0);

    static constexpr int32_t kDirs[6][3] = {
        {-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}
    };

    for (int i = 0; i < 1500; ++i) {
        const int32_t px = x + wg_rng_next_int_bound(&rng, 8) - wg_rng_next_int_bound(&rng, 8);
        const int32_t py = y - wg_rng_next_int_bound(&rng, 12);
        const int32_t pz = z + wg_rng_next_int_bound(&rng, 8) - wg_rng_next_int_bound(&rng, 8);

        if (view.get_block(px, py, pz) != id::kAir) {
            continue;
        }

        int glow_neighbors = 0;
        for (const auto& dir : kDirs) {
            if (view.get_block(px + dir[0], py + dir[1], pz + dir[2]) == id::kGlowstone) {
                ++glow_neighbors;
            }
        }

        if (glow_neighbors == 1) {
            view.set_block(px, py, pz, id::kGlowstone, 0);
        }
    }

    return true;
}

bool gen_nether_fire(const ChunkWindowView& view,
                     wg_java_rng& rng,
                     int32_t x,
                     int32_t y,
                     int32_t z) noexcept {
    for (int i = 0; i < 64; ++i) {
        const int32_t px = x + wg_rng_next_int_bound(&rng, 8) - wg_rng_next_int_bound(&rng, 8);
        const int32_t py = y + wg_rng_next_int_bound(&rng, 4) - wg_rng_next_int_bound(&rng, 4);
        const int32_t pz = z + wg_rng_next_int_bound(&rng, 8) - wg_rng_next_int_bound(&rng, 8);

        if (view.get_block(px, py, pz) == id::kAir &&
            view.get_block(px, py - 1, pz) == id::kNetherrack) {
            view.set_block(px, py, pz, id::kFire, 0);
        }
    }

    return true;
}

} // namespace wg_internal
