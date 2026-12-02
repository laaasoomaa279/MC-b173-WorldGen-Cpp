#include "internal.hpp"

#include <cmath>
#include <cstdlib>
#include <vector>

namespace wg_internal {

namespace {

/**
 * Checks whether a block is valid for tree clearance at height yy.
 * At the base y (yy == y), grass, dirt, or existing log are tolerated alongside air and leaves.
 */
inline bool is_tree_clear_block(uint8_t blk, int32_t yy, int32_t base_y) noexcept {
    if (is_air_or_leaves(blk)) {
        return true;
    }
    return yy == base_y && (blk == id::kGrass || blk == id::kDirt || blk == id::kLog);
}

/**
 * Verifies vertical bounds, 3D canopy/trunk clearance, and valid soil below (x, y, z).
 * If valid, converts the soil block at (x, y - 1, z) to dirt and returns true.
 */
template <typename RadiusFn>
bool check_clearance_and_prepare_soil(const ChunkWindowView& view,
                                      int32_t x,
                                      int32_t y,
                                      int32_t z,
                                      int32_t height,
                                      RadiusFn&& radius_at_y) noexcept {
    if (y < 1 || y + height + 1 > WG_CHUNK_HEIGHT) {
        return false;
    }

    for (int32_t yy = y; yy <= y + 1 + height; ++yy) {
        if (yy < 0 || yy >= WG_CHUNK_HEIGHT) {
            return false;
        }
        const int32_t rad = radius_at_y(yy);
        for (int32_t px = x - rad; px <= x + rad; ++px) {
            for (int32_t pz = z - rad; pz <= z + rad; ++pz) {
                const uint8_t blk = view.get_block(px, yy, pz);
                if (!is_tree_clear_block(blk, yy, y)) {
                    return false;
                }
            }
        }
    }

    const uint8_t soil = view.get_block(x, y - 1, z);
    if (!is_grass_or_dirt(soil) || y >= WG_CHUNK_HEIGHT - height - 1) {
        return false;
    }

    view.set_block(x, y - 1, z, id::kDirt, 0);
    return true;
}

/**
 * Places a vertical tree trunk of log blocks with the given metadata over [0 .. trunk_height - 1].
 */
void place_vertical_trunk(const ChunkWindowView& view,
                          int32_t x,
                          int32_t y,
                          int32_t z,
                          int32_t trunk_height,
                          uint8_t wood_meta) noexcept {
    for (int32_t dy = 0; dy < trunk_height; ++dy) {
        const uint8_t blk = view.get_block(x, y + dy, z);
        if (is_air_or_leaves(blk)) {
            view.set_block(x, y + dy, z, id::kLog, wood_meta);
        }
    }
}

/**
 * Places a square layer of spruce leaves centered at (x, yy, z) with clipped corners when rad > 0.
 */
void place_spruce_leaf_layer(const ChunkWindowView& view,
                             int32_t x,
                             int32_t yy,
                             int32_t z,
                             int32_t rad) noexcept {
    for (int32_t px = x - rad; px <= x + rad; ++px) {
        const int32_t dx = px - x;
        for (int32_t pz = z - rad; pz <= z + rad; ++pz) {
            const int32_t dz = pz - z;
            if (std::abs(dx) == rad && std::abs(dz) == rad && rad > 0) {
                continue;
            }
            if (!is_solid_opaque(view.get_block(px, yy, pz))) {
                view.set_block(px, yy, pz, id::kLeaves, 1);
            }
        }
    }
}

/**
 * Encapsulates Beta 1.7.3 WorldGenBigTree state and generation passes for a single tree.
 */
struct BigTreeBuilder {
    static constexpr double kHeightAttenuation = 0.618;
    static constexpr double kBranchSlope       = 0.381;
    static constexpr double kScaleWidth        = 1.0;
    static constexpr double kLeafDensity       = 1.0;
    static constexpr int32_t kHeightLimitLimit = 12;
    static constexpr int32_t kLeafDistLimit    = 4;
    static constexpr double kPiApprox          = 3.1415899999999999;

    static constexpr int kOtherCoordPairs[6] = {2, 0, 0, 1, 2, 1};

    struct LeafNode {
        int32_t x = 0;
        int32_t y = 0;
        int32_t z = 0;
        int32_t branch_y = 0;
    };

    const ChunkWindowView& view;
    wg_java_rng tree_rng{};
    int32_t base_pos[3]{};
    int32_t height_limit = 0;
    int32_t height = 0;
    std::vector<LeafNode> leaf_nodes{};

    BigTreeBuilder(const ChunkWindowView& v, wg_java_rng& parent_rng, int32_t x, int32_t y, int32_t z) noexcept
        : view(v), base_pos{x, y, z} {
        wg_rng_seed(&tree_rng, wg_rng_next_long(&parent_rng));
        height_limit = 5 + wg_rng_next_int_bound(&tree_rng, kHeightLimitLimit);
    }

    static int find_major_axis(const int32_t delta[3]) noexcept {
        int major = 0;
        for (int axis = 1; axis < 3; ++axis) {
            if (std::abs(delta[axis]) > std::abs(delta[major])) {
                major = axis;
            }
        }
        return major;
    }

    int32_t check_block_line(const int32_t start[3], const int32_t end[3]) const noexcept {
        const int32_t delta[3] = {end[0] - start[0], end[1] - start[1], end[2] - start[2]};
        const int major = find_major_axis(delta);
        if (delta[major] == 0) {
            return -1;
        }

        const int axis1 = kOtherCoordPairs[major];
        const int axis2 = kOtherCoordPairs[major + 3];
        const int32_t step = (delta[major] > 0) ? 1 : -1;
        const double slope1 = static_cast<double>(delta[axis1]) / static_cast<double>(delta[major]);
        const double slope2 = static_cast<double>(delta[axis2]) / static_cast<double>(delta[major]);

        int32_t pos[3]{};
        int32_t i = 0;
        const int32_t limit = delta[major] + step;
        for (; i != limit; i += step) {
            pos[major] = start[major] + i;
            pos[axis1] = java_floor_double(static_cast<double>(start[axis1]) + static_cast<double>(i) * slope1);
            pos[axis2] = java_floor_double(static_cast<double>(start[axis2]) + static_cast<double>(i) * slope2);
            if (!is_air_or_leaves(view.get_block(pos[0], pos[1], pos[2]))) {
                break;
            }
        }
        return (i == limit) ? -1 : std::abs(i);
    }

    void place_block_line(const int32_t start[3], const int32_t end[3], uint8_t blk_id) const noexcept {
        const int32_t delta[3] = {end[0] - start[0], end[1] - start[1], end[2] - start[2]};
        const int major = find_major_axis(delta);
        if (delta[major] == 0) {
            return;
        }

        const int axis1 = kOtherCoordPairs[major];
        const int axis2 = kOtherCoordPairs[major + 3];
        const int32_t step = (delta[major] > 0) ? 1 : -1;
        const double slope1 = static_cast<double>(delta[axis1]) / static_cast<double>(delta[major]);
        const double slope2 = static_cast<double>(delta[axis2]) / static_cast<double>(delta[major]);

        int32_t pos[3]{};
        const int32_t limit = delta[major] + step;
        for (int32_t i = 0; i != limit; i += step) {
            pos[major] = java_floor_double(static_cast<double>(start[major] + i) + 0.5);
            pos[axis1] = java_floor_double(static_cast<double>(start[axis1]) + static_cast<double>(i) * slope1 + 0.5);
            pos[axis2] = java_floor_double(static_cast<double>(start[axis2]) + static_cast<double>(i) * slope2 + 0.5);
            view.set_block(pos[0], pos[1], pos[2], blk_id, 0);
        }
    }

    float layer_size(int32_t y_rel) const noexcept {
        if (static_cast<double>(y_rel) < static_cast<double>(static_cast<float>(height_limit)) * 0.3) {
            return -1.618f;
        }
        const float half = static_cast<float>(height_limit) / 2.0f;
        const float dist = half - static_cast<float>(y_rel);
        float radius = 0.0f;
        if (dist == 0.0f) {
            radius = half;
        } else if (std::abs(dist) >= half) {
            radius = 0.0f;
        } else {
            const double h_abs = static_cast<double>(std::abs(half));
            const double d_abs = static_cast<double>(std::abs(dist));
            radius = static_cast<float>(std::sqrt(h_abs * h_abs - d_abs * d_abs));
        }
        return radius * 0.5f;
    }

    static float leaf_size(int32_t dy) noexcept {
        if (dy < 0 || dy >= kLeafDistLimit) {
            return -1.0f;
        }
        return (dy != 0 && dy != kLeafDistLimit - 1) ? 3.0f : 2.0f;
    }

    bool valid_tree_location() noexcept {
        if (base_pos[1] < 1 || base_pos[1] >= WG_CHUNK_HEIGHT) {
            return false;
        }
        const uint8_t soil = view.get_block(base_pos[0], base_pos[1] - 1, base_pos[2]);
        if (!is_grass_or_dirt(soil)) {
            return false;
        }
        const int32_t top[3] = {base_pos[0], base_pos[1] + height_limit - 1, base_pos[2]};
        const int32_t clear_len = check_block_line(base_pos, top);
        if (clear_len == -1) {
            return true;
        }
        if (clear_len < 6) {
            return false;
        }
        height_limit = clear_len;
        return true;
    }

    void generate_leaf_node_list() noexcept {
        height = java_double_to_int32(static_cast<double>(height_limit) * kHeightAttenuation);
        if (height >= height_limit) {
            height = height_limit - 1;
        }

        const double cluster_term = (kLeafDensity * static_cast<double>(height_limit)) / 13.0;
        int32_t clusters_per_y = java_double_to_int32(1.382 + cluster_term * cluster_term);
        if (clusters_per_y < 1) {
            clusters_per_y = 1;
        }

        const int32_t trunk_top_y = base_pos[1] + height;
        int32_t cur_y = (base_pos[1] + height_limit) - kLeafDistLimit;
        int32_t y_rel = cur_y - base_pos[1];

        leaf_nodes.reserve(static_cast<size_t>(clusters_per_y * height_limit));
        leaf_nodes.push_back(LeafNode{base_pos[0], cur_y, base_pos[2], trunk_top_y});
        --cur_y;

        while (y_rel >= 0) {
            const float rad = layer_size(y_rel);
            if (rad >= 0.0f) {
                for (int32_t k = 0; k < clusters_per_y; ++k) {
                    const double dist = kScaleWidth * static_cast<double>(rad) *
                                        (static_cast<double>(wg_rng_next_float(&tree_rng)) + 0.328);
                    const double angle = static_cast<double>(wg_rng_next_float(&tree_rng)) * 2.0 * kPiApprox;
                    const int32_t nx = java_floor_double(dist * std::sin(angle) + static_cast<double>(base_pos[0]) + 0.5);
                    const int32_t nz = java_floor_double(dist * std::cos(angle) + static_cast<double>(base_pos[2]) + 0.5);
                    const int32_t node_bot[3] = {nx, cur_y, nz};
                    const int32_t node_top[3] = {nx, cur_y + kLeafDistLimit, nz};
                    if (check_block_line(node_bot, node_top) != -1) {
                        continue;
                    }

                    const double dx = static_cast<double>(std::abs(base_pos[0] - nx));
                    const double dz = static_cast<double>(std::abs(base_pos[2] - nz));
                    const double horiz_dist = std::sqrt(dx * dx + dz * dz);
                    const double drop = horiz_dist * kBranchSlope;
                    const int32_t branch_y = (static_cast<double>(cur_y) - drop > static_cast<double>(trunk_top_y))
                                                 ? trunk_top_y
                                                 : java_double_to_int32(static_cast<double>(cur_y) - drop);
                    const int32_t branch_start[3] = {base_pos[0], branch_y, base_pos[2]};
                    if (check_block_line(branch_start, node_bot) == -1) {
                        leaf_nodes.push_back(LeafNode{nx, cur_y, nz, branch_y});
                    }
                }
            }
            --cur_y;
            --y_rel;
        }
    }

    void gen_tree_layer(int32_t cx, int32_t cy, int32_t cz, float rad) const noexcept {
        const int32_t irad = java_double_to_int32(static_cast<double>(rad) + 0.618);
        for (int32_t dx = -irad; dx <= irad; ++dx) {
            const double ox = static_cast<double>(std::abs(dx)) + 0.5;
            for (int32_t dz = -irad; dz <= irad; ++dz) {
                const double oz = static_cast<double>(std::abs(dz)) + 0.5;
                if (std::sqrt(ox * ox + oz * oz) <= static_cast<double>(rad)) {
                    const uint8_t blk = view.get_block(cx + dx, cy, cz + dz);
                    if (is_air_or_leaves(blk)) {
                        view.set_block(cx + dx, cy, cz + dz, id::kLeaves, 0);
                    }
                }
            }
        }
    }

    void generate_leaves() const noexcept {
        for (const LeafNode& node : leaf_nodes) {
            for (int32_t dy = 0; dy < kLeafDistLimit; ++dy) {
                gen_tree_layer(node.x, node.y + dy, node.z, leaf_size(dy));
            }
        }
    }

    void generate_trunk() const noexcept {
        const int32_t start[3] = {base_pos[0], base_pos[1], base_pos[2]};
        const int32_t end[3]   = {base_pos[0], base_pos[1] + height, base_pos[2]};
        place_block_line(start, end, id::kLog);
    }

    void generate_leaf_node_bases() const noexcept {
        int32_t start[3] = {base_pos[0], base_pos[1], base_pos[2]};
        for (const LeafNode& node : leaf_nodes) {
            start[1] = node.branch_y;
            const int32_t rel_y = start[1] - base_pos[1];
            if (static_cast<double>(rel_y) >= static_cast<double>(height_limit) * 0.2) {
                const int32_t end[3] = {node.x, node.y, node.z};
                place_block_line(start, end, id::kLog);
            }
        }
    }

    bool generate() noexcept {
        if (!valid_tree_location()) {
            return false;
        }
        generate_leaf_node_list();
        generate_leaves();
        generate_trunk();
        generate_leaf_node_bases();
        return true;
    }
};

} // namespace

bool gen_tree_standard(const ChunkWindowView& view,
                       wg_java_rng& rng,
                       int32_t x,
                       int32_t y,
                       int32_t z,
                       uint8_t wood_meta) noexcept {
    const int32_t height = wg_rng_next_int_bound(&rng, 3) + (wood_meta == 2 ? 5 : 4);
    const auto radius_fn = [y, height](int32_t yy) noexcept -> int32_t {
        if (yy == y) {
            return 0;
        }
        if (yy >= y + height - 1) {
            return 2;
        }
        return 1;
    };

    if (!check_clearance_and_prepare_soil(view, x, y, z, height, radius_fn)) {
        return false;
    }

    for (int32_t yy = y - 3 + height; yy <= y + height; ++yy) {
        const int32_t dist = yy - (y + height);
        const int32_t rad = 1 - dist / 2;
        for (int32_t px = x - rad; px <= x + rad; ++px) {
            const int32_t dx = px - x;
            for (int32_t pz = z - rad; pz <= z + rad; ++pz) {
                const int32_t dz = pz - z;
                if (std::abs(dx) == rad && std::abs(dz) == rad &&
                    (wg_rng_next_int_bound(&rng, 2) == 0 || dist == 0)) {
                    continue;
                }
                if (!is_solid_opaque(view.get_block(px, yy, pz))) {
                    view.set_block(px, yy, pz, id::kLeaves, wood_meta);
                }
            }
        }
    }

    place_vertical_trunk(view, x, y, z, height, wood_meta);
    return true;
}

bool gen_tree_big(const ChunkWindowView& view,
                  wg_java_rng& rng,
                  int32_t x,
                  int32_t y,
                  int32_t z) noexcept {
    BigTreeBuilder builder(view, rng, x, y, z);
    return builder.generate();
}

bool gen_tree_taiga1(const ChunkWindowView& view,
                     wg_java_rng& rng,
                     int32_t x,
                     int32_t y,
                     int32_t z) noexcept {
    const int32_t height = wg_rng_next_int_bound(&rng, 5) + 7;
    const int32_t trunk_base = height - wg_rng_next_int_bound(&rng, 2) - 3;
    const int32_t top_span = height - trunk_base;
    const int32_t max_rad = 1 + wg_rng_next_int_bound(&rng, top_span + 1);

    const auto radius_fn = [y, trunk_base, max_rad](int32_t yy) noexcept -> int32_t {
        return (yy - y < trunk_base) ? 0 : max_rad;
    };

    if (!check_clearance_and_prepare_soil(view, x, y, z, height, radius_fn)) {
        return false;
    }

    int32_t rad = 0;
    for (int32_t yy = y + height; yy >= y + trunk_base; --yy) {
        place_spruce_leaf_layer(view, x, yy, z, rad);
        if (rad >= 1 && yy == y + trunk_base + 1) {
            --rad;
        } else if (rad < max_rad) {
            ++rad;
        }
    }

    place_vertical_trunk(view, x, y, z, height - 1, 1);
    return true;
}

bool gen_tree_taiga2(const ChunkWindowView& view,
                     wg_java_rng& rng,
                     int32_t x,
                     int32_t y,
                     int32_t z) noexcept {
    const int32_t height = wg_rng_next_int_bound(&rng, 4) + 6;
    const int32_t trunk_base = 1 + wg_rng_next_int_bound(&rng, 2);
    const int32_t leaf_layers = height - trunk_base;
    const int32_t max_rad = 2 + wg_rng_next_int_bound(&rng, 2);

    const auto radius_fn = [y, trunk_base, max_rad](int32_t yy) noexcept -> int32_t {
        return (yy - y < trunk_base) ? 0 : max_rad;
    };

    if (!check_clearance_and_prepare_soil(view, x, y, z, height, radius_fn)) {
        return false;
    }

    int32_t rad = wg_rng_next_int_bound(&rng, 2);
    int32_t tier_limit = 1;
    bool reset_to_one = false;

    for (int32_t step = 0; step <= leaf_layers; ++step) {
        const int32_t yy = (y + height) - step;
        place_spruce_leaf_layer(view, x, yy, z, rad);
        if (rad >= tier_limit) {
            rad = reset_to_one ? 1 : 0;
            reset_to_one = true;
            if (++tier_limit > max_rad) {
                tier_limit = max_rad;
            }
        } else {
            ++rad;
        }
    }

    const int32_t top_trim = wg_rng_next_int_bound(&rng, 3);
    place_vertical_trunk(view, x, y, z, height - top_trim, 1);
    return true;
}

} // namespace wg_internal
