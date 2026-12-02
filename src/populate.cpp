#include "internal.hpp"

#include <cstdint>

namespace wg_internal {
namespace {

inline int32_t rnd(wg_java_rng& rng, int32_t bound) noexcept {
    return wg_rng_next_int_bound(&rng, bound);
}

wg_java_rng seed_populate_rng(int64_t world_seed, int32_t cx, int32_t cz) noexcept {
    wg_java_rng rng{};
    wg_rng_seed(&rng, world_seed);
    const int64_t k = (wg_rng_next_long(&rng) / 2LL) * 2LL + 1LL;
    const int64_t l = (wg_rng_next_long(&rng) / 2LL) * 2LL + 1LL;
    const uint64_t mix =
        (static_cast<uint64_t>(static_cast<int64_t>(cx)) * static_cast<uint64_t>(k)) +
        (static_cast<uint64_t>(static_cast<int64_t>(cz)) * static_cast<uint64_t>(l));
    wg_rng_seed(&rng, static_cast<int64_t>(mix ^ static_cast<uint64_t>(world_seed)));
    return rng;
}

int32_t top_non_air_y(const ChunkWindowView& view, int32_t wx, int32_t wz) noexcept {
    for (int32_t y = WG_CHUNK_HEIGHT - 1; y >= 0; --y) {
        if (view.get_block(wx, y, wz) != id::kAir) return y;
    }
    return -1;
}

int32_t drop_air_leaves(const ChunkWindowView& view, int32_t x, int32_t y, int32_t z) noexcept {
    while (y > 0) {
        const uint8_t b = view.get_block(x, y, z);
        if (b != id::kAir && b != id::kLeaves) break;
        --y;
    }
    return y;
}

void pick_scatter(wg_java_rng& rng, int32_t x, int32_t y, int32_t z,
                  int32_t& dx, int32_t& dy, int32_t& dz, int32_t rx, int32_t ry) noexcept {
    dx = x + rnd(rng, rx) - rnd(rng, rx);
    dy = y + rnd(rng, ry) - rnd(rng, ry);
    dz = z + rnd(rng, rx) - rnd(rng, rx);
}

bool roll_dungeon_loot(wg_java_rng& rng, wg_loot_item& out) noexcept {
    out = wg_loot_item{};
    switch (rnd(rng, 11)) {
        case 0: out.item_id = id::kItemSaddle;    out.count = 1; return true;
        case 1: out.item_id = id::kItemIronIngot; out.count = static_cast<uint8_t>(rnd(rng, 4) + 1); return true;
        case 2: out.item_id = id::kItemBread;     out.count = 1; return true;
        case 3: out.item_id = id::kItemWheat;     out.count = static_cast<uint8_t>(rnd(rng, 4) + 1); return true;
        case 4: out.item_id = id::kItemGunpowder; out.count = static_cast<uint8_t>(rnd(rng, 4) + 1); return true;
        case 5: out.item_id = id::kItemString;    out.count = static_cast<uint8_t>(rnd(rng, 4) + 1); return true;
        case 6: out.item_id = id::kItemBucket;    out.count = 1; return true;
        case 7:
            if (rnd(rng, 100) != 0) return false;
            out.item_id = id::kItemGoldenApple; out.count = 1; return true;
        case 8:
            if (rnd(rng, 2) != 0) return false;
            out.item_id = id::kItemRedstone; out.count = static_cast<uint8_t>(rnd(rng, 4) + 1); return true;
        case 9:
            if (rnd(rng, 10) != 0) return false;
            out.item_id = static_cast<uint16_t>(id::kItemRecord13 + rnd(rng, 2)); out.count = 1; return true;
        case 10:
            out.item_id = id::kItemDye; out.meta = 3; out.count = 1; return true;
        default:
            return false;
    }
}

bool gen_dungeon(const ChunkWindowView& view, wg_java_rng& rng, int32_t x, int32_t y, int32_t z) noexcept {
    constexpr int32_t kHeight = 3;
    const int32_t rx = rnd(rng, 2) + 2;
    const int32_t rz = rnd(rng, 2) + 2;
    int32_t openings = 0;

    for (int32_t dx = x - rx - 1; dx <= x + rx + 1; ++dx) {
        for (int32_t dy = y - 1; dy <= y + kHeight + 1; ++dy) {
            for (int32_t dz = z - rz - 1; dz <= z + rz + 1; ++dz) {
                const uint8_t blk = view.get_block(dx, dy, dz);
                const bool solid = is_solid_opaque(blk);
                if ((dy == y - 1 || dy == y + kHeight + 1) && !solid) return false;
                const bool wall = (dx == x - rx - 1 || dx == x + rx + 1 || dz == z - rz - 1 || dz == z + rz + 1);
                if (wall && dy == y && blk == id::kAir && view.get_block(dx, dy + 1, dz) == id::kAir) {
                    ++openings;
                }
            }
        }
    }
    if (openings < 1 || openings > 5) return false;

    for (int32_t dx = x - rx - 1; dx <= x + rx + 1; ++dx) {
        for (int32_t dy = y + kHeight; dy >= y - 1; --dy) {
            for (int32_t dz = z - rz - 1; dz <= z + rz + 1; ++dz) {
                const bool shell = (dx == x - rx - 1 || dy == y - 1 || dz == z - rz - 1 ||
                                    dx == x + rx + 1 || dy == y + kHeight + 1 || dz == z + rz + 1);
                if (!shell) {
                    view.set_block(dx, dy, dz, id::kAir);
                } else if (dy >= 0 && !is_solid_opaque(view.get_block(dx, dy - 1, dz))) {
                    view.set_block(dx, dy, dz, id::kAir);
                } else if (is_solid_opaque(view.get_block(dx, dy, dz))) {
                    const uint8_t mat = (dy == y - 1 && rnd(rng, 4) != 0) ? id::kMossyCobblestone : id::kCobblestone;
                    view.set_block(dx, dy, dz, mat);
                }
            }
        }
    }

    for (int chest_num = 0; chest_num < 2; ++chest_num) {
        for (int attempt = 0; attempt < 3; ++attempt) {
            const int32_t cx = x + rnd(rng, rx * 2 + 1) - rx;
            const int32_t cz = z + rnd(rng, rz * 2 + 1) - rz;
            if (view.get_block(cx, y, cz) != id::kAir) continue;
            int adj = 0;
            if (is_solid_opaque(view.get_block(cx - 1, y, cz))) ++adj;
            if (is_solid_opaque(view.get_block(cx + 1, y, cz))) ++adj;
            if (is_solid_opaque(view.get_block(cx, y, cz - 1))) ++adj;
            if (is_solid_opaque(view.get_block(cx, y, cz + 1))) ++adj;
            if (adj != 1) continue;

            view.set_block(cx, y, cz, id::kChest);
            wg_chest_placement* chest = view.alloc_chest(cx, y, cz);
            for (int roll = 0; roll < WG_DUNGEON_MAX_LOOT_ROLLS; ++roll) {
                wg_loot_item item{};
                if (roll_dungeon_loot(rng, item) && chest && chest->item_count < WG_DUNGEON_MAX_LOOT_ROLLS) {
                    item.slot = static_cast<uint8_t>(rnd(rng, WG_DUNGEON_CHEST_SLOTS));
                    chest->items[chest->item_count++] = item;
                }
            }
            break;
        }
    }

    view.set_block(x, y, z, id::kMobSpawner);
    const int32_t mob = rnd(rng, 4);
    const wg_spawner_kind kind = (mob == 0) ? WG_SPAWNER_SKELETON : ((mob == 3) ? WG_SPAWNER_SPIDER : WG_SPAWNER_ZOMBIE);
    view.record_spawner(x, y, z, kind);
    return true;
}

void gen_flowers(const ChunkWindowView& view, wg_java_rng& rng, int32_t x, int32_t y, int32_t z, uint8_t block_id) noexcept {
    const bool mushroom = (block_id == id::kBrownMushroom || block_id == id::kRedMushroom);
    for (int i = 0; i < 64; ++i) {
        int32_t dx = 0, dy = 0, dz = 0;
        pick_scatter(rng, x, y, z, dx, dy, dz, 8, 4);
        if (dy <= 0 || dy >= WG_CHUNK_HEIGHT || view.get_block(dx, dy, dz) != id::kAir) continue;
        const uint8_t below = view.get_block(dx, dy - 1, dz);
        const int32_t top_y = top_non_air_y(view, dx, dz) + 1;
        if (mushroom ? (is_solid_opaque(below) && top_y > dy) : (is_grass_or_dirt(below) && top_y <= dy)) {
            view.set_block(dx, dy, dz, block_id);
        }
    }
}

void gen_tall_grass(const ChunkWindowView& view, wg_java_rng& rng, int32_t x, int32_t y, int32_t z, uint8_t meta) noexcept {
    y = drop_air_leaves(view, x, y, z);
    for (int i = 0; i < 128; ++i) {
        int32_t dx = 0, dy = 0, dz = 0;
        pick_scatter(rng, x, y, z, dx, dy, dz, 8, 4);
        if (dy > 0 && dy < WG_CHUNK_HEIGHT && view.get_block(dx, dy, dz) == id::kAir &&
            is_grass_or_dirt(view.get_block(dx, dy - 1, dz))) {
            view.set_block(dx, dy, dz, id::kTallGrass, meta);
        }
    }
}

void gen_dead_bush(const ChunkWindowView& view, wg_java_rng& rng, int32_t x, int32_t y, int32_t z) noexcept {
    y = drop_air_leaves(view, x, y, z);
    for (int i = 0; i < 4; ++i) {
        int32_t dx = 0, dy = 0, dz = 0;
        pick_scatter(rng, x, y, z, dx, dy, dz, 8, 4);
        if (dy > 0 && dy < WG_CHUNK_HEIGHT && view.get_block(dx, dy, dz) == id::kAir &&
            view.get_block(dx, dy - 1, dz) == id::kSand) {
            view.set_block(dx, dy, dz, id::kDeadBush);
        }
    }
}

void gen_sugarcane(const ChunkWindowView& view, wg_java_rng& rng, int32_t x, int32_t y, int32_t z) noexcept {
    for (int i = 0; i < 20; ++i) {
        const int32_t dx = x + rnd(rng, 4) - rnd(rng, 4);
        const int32_t dz = z + rnd(rng, 4) - rnd(rng, 4);
        if (y <= 0 || y >= WG_CHUNK_HEIGHT || view.get_block(dx, y, dz) != id::kAir) continue;
        const uint8_t below = view.get_block(dx, y - 1, dz);
        if (below != id::kGrass && below != id::kDirt && below != id::kSand) continue;
        const bool water_adj = is_water(view.get_block(dx - 1, y - 1, dz)) || is_water(view.get_block(dx + 1, y - 1, dz)) ||
                               is_water(view.get_block(dx, y - 1, dz - 1)) || is_water(view.get_block(dx, y - 1, dz + 1));
        if (!water_adj) continue;
        const int32_t h = 2 + rnd(rng, rnd(rng, 3) + 1);
        for (int32_t k = 0; k < h && y + k < WG_CHUNK_HEIGHT && view.get_block(dx, y + k, dz) == id::kAir; ++k) {
            view.set_block(dx, y + k, dz, id::kSugarCane);
        }
    }
}

void gen_pumpkin(const ChunkWindowView& view, wg_java_rng& rng, int32_t x, int32_t y, int32_t z) noexcept {
    for (int i = 0; i < 64; ++i) {
        int32_t dx = 0, dy = 0, dz = 0;
        pick_scatter(rng, x, y, z, dx, dy, dz, 8, 4);
        if (dy > 0 && dy < WG_CHUNK_HEIGHT && view.get_block(dx, dy, dz) == id::kAir &&
            view.get_block(dx, dy - 1, dz) == id::kGrass) {
            view.set_block(dx, dy, dz, id::kPumpkin, static_cast<uint8_t>(rnd(rng, 4)));
        }
    }
}

void gen_cactus(const ChunkWindowView& view, wg_java_rng& rng, int32_t x, int32_t y, int32_t z) noexcept {
    for (int i = 0; i < 10; ++i) {
        int32_t dx = 0, dy = 0, dz = 0;
        pick_scatter(rng, x, y, z, dx, dy, dz, 8, 4);
        if (dy <= 0 || dy >= WG_CHUNK_HEIGHT || view.get_block(dx, dy, dz) != id::kAir) continue;
        const int32_t h = 1 + rnd(rng, rnd(rng, 3) + 1);
        for (int32_t k = 0; k < h; ++k) {
            const int32_t cy = dy + k;
            if (cy >= WG_CHUNK_HEIGHT || view.get_block(dx, cy, dz) != id::kAir) break;
            const uint8_t below = view.get_block(dx, cy - 1, dz);
            if (below != id::kSand && below != id::kCactus) break;
            if (is_solid_opaque(view.get_block(dx - 1, cy, dz)) || is_solid_opaque(view.get_block(dx + 1, cy, dz)) ||
                is_solid_opaque(view.get_block(dx, cy, dz - 1)) || is_solid_opaque(view.get_block(dx, cy, dz + 1))) {
                break;
            }
            view.set_block(dx, cy, dz, id::kCactus);
        }
    }
}

void gen_spring(const ChunkWindowView& view, int32_t x, int32_t y, int32_t z, uint8_t liquid_id) noexcept {
    if (y <= 0 || y >= WG_CHUNK_HEIGHT - 1) return;
    if (view.get_block(x, y + 1, z) != id::kStone || view.get_block(x, y - 1, z) != id::kStone) return;
    const uint8_t c = view.get_block(x, y, z);
    if (c != id::kAir && c != id::kStone) return;
    int stone = 0, air = 0;
    const int32_t ox[4] = {-1, 1, 0, 0};
    const int32_t oz[4] = {0, 0, -1, 1};
    for (int d = 0; d < 4; ++d) {
        const uint8_t nb = view.get_block(x + ox[d], y, z + oz[d]);
        if (nb == id::kStone) ++stone;
        else if (nb == id::kAir) ++air;
    }
    if (stone == 3 && air == 1) view.set_block(x, y, z, liquid_id);
}

void gen_nether_lava(const ChunkWindowView& view, int32_t x, int32_t y, int32_t z) noexcept {
    if (y <= 0 || y >= WG_CHUNK_HEIGHT - 1 || view.get_block(x, y + 1, z) != id::kNetherrack) return;
    const uint8_t c = view.get_block(x, y, z);
    if (c != id::kAir && c != id::kNetherrack) return;
    int rack = 0, air = 0;
    const int32_t ox[5] = {-1, 1, 0, 0, 0};
    const int32_t oy[5] = {0, 0, 0, 0, -1};
    const int32_t oz[5] = {0, 0, -1, 1, 0};
    for (int d = 0; d < 5; ++d) {
        const uint8_t nb = view.get_block(x + ox[d], y + oy[d], z + oz[d]);
        if (nb == id::kNetherrack) ++rack;
        else if (nb == id::kAir) ++air;
    }
    if (rack == 4 && air == 1) view.set_block(x, y, z, id::kLavaFlowing);
}

void dispatch_tree(const ChunkWindowView& view, wg_java_rng& rng, wg_biome biome, int32_t x, int32_t y, int32_t z) noexcept {
    if (biome == WG_BIOME_TAIGA) {
        if (rnd(rng, 3) == 0) gen_tree_taiga1(view, rng, x, y, z);
        else gen_tree_taiga2(view, rng, x, y, z);
    } else if (biome == WG_BIOME_FOREST) {
        if (rnd(rng, 5) == 0) gen_tree_standard(view, rng, x, y, z, 2);
        else if (rnd(rng, 3) == 0) gen_tree_big(view, rng, x, y, z);
        else gen_tree_standard(view, rng, x, y, z, 0);
    } else if (biome == WG_BIOME_RAINFOREST) {
        if (rnd(rng, 3) == 0) gen_tree_big(view, rng, x, y, z);
        else gen_tree_standard(view, rng, x, y, z, 0);
    } else {
        if (rnd(rng, 10) == 0) gen_tree_big(view, rng, x, y, z);
        else gen_tree_standard(view, rng, x, y, z, 0);
    }
}

void populate_overworld_ores(const ChunkWindowView& view, wg_java_rng& rng, int32_t x0, int32_t z0) noexcept {
    for (int i = 0; i < 10; ++i) {
        gen_clay(view, rng, x0 + rnd(rng, 16), rnd(rng, 128), z0 + rnd(rng, 16), 32);
    }
    struct OreSpec { uint8_t blk; int tries; int max_y; int size; };
    static constexpr OreSpec kOres[] = {
        {id::kDirt, 20, 128, 32}, {id::kGravel, 10, 128, 32}, {id::kCoalOre, 20, 128, 16},
        {id::kIronOre, 20, 64, 8}, {id::kGoldOre, 2, 32, 8}, {id::kRedstoneOre, 8, 16, 7},
        {id::kDiamondOre, 1, 16, 7},
    };
    for (const OreSpec& s : kOres) {
        for (int i = 0; i < s.tries; ++i) {
            gen_minable(view, rng, x0 + rnd(rng, 16), rnd(rng, s.max_y), z0 + rnd(rng, 16), s.blk, s.size);
        }
    }
    gen_minable(view, rng, x0 + rnd(rng, 16), rnd(rng, 16) + rnd(rng, 16), z0 + rnd(rng, 16), id::kLapisOre, 6);
}

void freeze_and_snow(const ChunkWindowView& view, int32_t x0, int32_t z0) noexcept {
    for (int32_t wx = x0 + 8; wx < x0 + 24; ++wx) {
        for (int32_t wz = z0 + 8; wz < z0 + 24; ++wz) {
            int lx = 0, lz = 0;
            const wg_chunk* ch = view.resolve(wx, wz, lx, lz);
            if (!ch || ch->temperature[height_idx(lx, lz)] >= 0.5f) continue;

            const int32_t top_y = top_non_air_y(view, wx, wz);
            if (top_y < 0) continue;
            const uint8_t top_blk = view.get_block(wx, top_y, wz);
            if (is_water(top_blk)) {
                view.set_block(wx, top_y, wz, id::kIce);
            } else if (top_y + 1 < WG_CHUNK_HEIGHT && is_solid_opaque(top_blk) &&
                       top_blk != id::kIce && view.get_block(wx, top_y + 1, wz) == id::kAir) {
                view.set_block(wx, top_y + 1, wz, id::kSnowLayer);
            }
        }
    }
}

} // namespace

void populate_overworld(const wg_generator& gen, int32_t cx, int32_t cz, const ChunkWindowView& view) noexcept {
    const int32_t x0 = cx * 16;
    const int32_t z0 = cz * 16;
    wg_biome biome = WG_BIOME_PLAINS;
    eval_climate_grid(gen, x0 + 16, z0 + 16, 1, 1, &biome, nullptr, nullptr);
    wg_java_rng rng = seed_populate_rng(gen.seed, cx, cz);

    if (biome != WG_BIOME_DESERT && rnd(rng, 4) == 0) {
        gen_lake(view, rng, x0 + rnd(rng, 16) + 8, rnd(rng, 128), z0 + rnd(rng, 16) + 8, id::kWaterStill);
    }
    if (rnd(rng, 8) == 0) {
        const int32_t lx = x0 + rnd(rng, 16) + 8;
        const int32_t ly = rnd(rng, rnd(rng, 120) + 8);
        const int32_t lz = z0 + rnd(rng, 16) + 8;
        if (ly < 64 || rnd(rng, 10) == 0) gen_lake(view, rng, lx, ly, lz, id::kLavaStill);
    }
    for (int i = 0; i < 8; ++i) {
        gen_dungeon(view, rng, x0 + rnd(rng, 16) + 8, rnd(rng, 128), z0 + rnd(rng, 16) + 8);
    }

    populate_overworld_ores(view, rng, x0, z0);

    const double tn = sample_perlin_point(gen.forest_noise, static_cast<double>(x0) * 0.5, static_cast<double>(z0) * 0.5);
    int32_t trees = java_double_to_int32((tn / 8.0 + wg_rng_next_double(&rng) * 4.0 + 4.0) / 3.0);
    if (trees < 0) trees = 0;
    if (rnd(rng, 10) == 0) ++trees;
    if (biome == WG_BIOME_FOREST || biome == WG_BIOME_RAINFOREST || biome == WG_BIOME_TAIGA) trees += 5;
    else if (biome == WG_BIOME_SEASONAL_FOREST) trees += 2;
    else if (biome == WG_BIOME_DESERT || biome == WG_BIOME_TUNDRA || biome == WG_BIOME_PLAINS) trees -= 20;
    if (trees > 64) trees = 64;

    for (int32_t i = 0; i < trees; ++i) {
        const int32_t tx = x0 + rnd(rng, 16) + 8;
        const int32_t tz = z0 + rnd(rng, 16) + 8;
        dispatch_tree(view, rng, biome, tx, top_non_air_y(view, tx, tz) + 1, tz);
    }

    for (int i = 0; i < 2; ++i) {
        gen_flowers(view, rng, x0 + rnd(rng, 16) + 8, rnd(rng, 128), z0 + rnd(rng, 16) + 8, id::kDandelion);
    }

    int grass_tries = 0;
    if (biome == WG_BIOME_FOREST || biome == WG_BIOME_SEASONAL_FOREST) grass_tries = 2;
    else if (biome == WG_BIOME_RAINFOREST || biome == WG_BIOME_PLAINS) grass_tries = 10;
    else if (biome == WG_BIOME_TAIGA) grass_tries = 1;
    for (int i = 0; i < grass_tries; ++i) {
        const uint8_t meta = ((biome == WG_BIOME_RAINFOREST || biome == WG_BIOME_TAIGA) && rnd(rng, 3) != 0) ? 2 : 1;
        gen_tall_grass(view, rng, x0 + rnd(rng, 16) + 8, rnd(rng, 128), z0 + rnd(rng, 16) + 8, meta);
    }

    if (biome == WG_BIOME_DESERT) {
        for (int i = 0; i < 2; ++i) {
            gen_dead_bush(view, rng, x0 + rnd(rng, 16) + 8, rnd(rng, 128), z0 + rnd(rng, 16) + 8);
        }
    }
    if (rnd(rng, 2) == 0) gen_flowers(view, rng, x0 + rnd(rng, 16) + 8, rnd(rng, 128), z0 + rnd(rng, 16) + 8, id::kRose);
    if (rnd(rng, 4) == 0) gen_flowers(view, rng, x0 + rnd(rng, 16) + 8, rnd(rng, 128), z0 + rnd(rng, 16) + 8, id::kBrownMushroom);
    if (rnd(rng, 8) == 0) gen_flowers(view, rng, x0 + rnd(rng, 16) + 8, rnd(rng, 128), z0 + rnd(rng, 16) + 8, id::kRedMushroom);

    for (int i = 0; i < 10; ++i) {
        gen_sugarcane(view, rng, x0 + rnd(rng, 16) + 8, rnd(rng, 128), z0 + rnd(rng, 16) + 8);
    }
    if (rnd(rng, 32) == 0) {
        gen_pumpkin(view, rng, x0 + rnd(rng, 16) + 8, rnd(rng, 128), z0 + rnd(rng, 16) + 8);
    }
    if (biome == WG_BIOME_DESERT) {
        for (int i = 0; i < 10; ++i) {
            gen_cactus(view, rng, x0 + rnd(rng, 16) + 8, rnd(rng, 128), z0 + rnd(rng, 16) + 8);
        }
    }
    for (int i = 0; i < 50; ++i) {
        const int32_t sx = x0 + rnd(rng, 16) + 8;
        const int32_t sy = rnd(rng, rnd(rng, 120) + 8);
        const int32_t sz = z0 + rnd(rng, 16) + 8;
        gen_spring(view, sx, sy, sz, id::kWaterFlowing);
    }
    for (int i = 0; i < 20; ++i) {
        const int32_t sx = x0 + rnd(rng, 16) + 8;
        const int32_t sy = rnd(rng, rnd(rng, rnd(rng, 112) + 8) + 8);
        const int32_t sz = z0 + rnd(rng, 16) + 8;
        gen_spring(view, sx, sy, sz, id::kLavaFlowing);
    }

    freeze_and_snow(view, x0, z0);
    for (wg_chunk* ch : view.chunks) wg_recompute_heightmap(ch);
}

void populate_nether(const wg_generator& gen, int32_t cx, int32_t cz, const ChunkWindowView& view) noexcept {
    const int32_t x0 = cx * 16;
    const int32_t z0 = cz * 16;
    wg_java_rng rng = seed_populate_rng(gen.seed, cx, cz);

    for (int i = 0; i < 8; ++i) {
        gen_nether_lava(view, x0 + rnd(rng, 16) + 8, rnd(rng, 120) + 4, z0 + rnd(rng, 16) + 8);
    }
    const int32_t fire_patches = rnd(rng, rnd(rng, 10) + 1) + 1;
    for (int i = 0; i < fire_patches; ++i) {
        gen_nether_fire(view, rng, x0 + rnd(rng, 16) + 8, rnd(rng, 120) + 4, z0 + rnd(rng, 16) + 8);
    }
    const int32_t heavy_glow = rnd(rng, rnd(rng, 10) + 1);
    for (int i = 0; i < heavy_glow; ++i) {
        gen_nether_glowstone(view, rng, x0 + rnd(rng, 16) + 8, rnd(rng, 120) + 4, z0 + rnd(rng, 16) + 8);
    }
    for (int i = 0; i < 10; ++i) {
        gen_nether_glowstone(view, rng, x0 + rnd(rng, 16) + 8, rnd(rng, 128), z0 + rnd(rng, 16) + 8);
    }
    if (rnd(rng, 1) == 0) {
        gen_flowers(view, rng, x0 + rnd(rng, 16) + 8, rnd(rng, 128), z0 + rnd(rng, 16) + 8, id::kBrownMushroom);
    }
    if (rnd(rng, 1) == 0) {
        gen_flowers(view, rng, x0 + rnd(rng, 16) + 8, rnd(rng, 128), z0 + rnd(rng, 16) + 8, id::kRedMushroom);
    }
    for (wg_chunk* ch : view.chunks) wg_recompute_heightmap(ch);
}

} // namespace wg_internal
