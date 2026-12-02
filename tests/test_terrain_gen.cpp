#include "worldgen.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <latch>
#include <memory>
#include <thread>
#include <vector>

namespace {

constexpr uint8_t kAir          = 0;
constexpr uint8_t kStone        = 1;
constexpr uint8_t kGrass        = 2;
constexpr uint8_t kBedrock      = 7;
constexpr uint8_t kWaterFlowing = 8;
constexpr uint8_t kWaterStill   = 9;
constexpr uint8_t kLavaFlowing  = 10;
constexpr uint8_t kLavaStill    = 11;
constexpr uint8_t kSand         = 12;
constexpr uint8_t kIronOre      = 15;
constexpr uint8_t kCoalOre      = 16;
constexpr uint8_t kLog          = 17;
constexpr uint8_t kLeaves       = 18;
constexpr uint8_t kFire         = 51;
constexpr uint8_t kMobSpawner   = 52;
constexpr uint8_t kChest        = 54;
constexpr uint8_t kNetherrack   = 87;
constexpr uint8_t kGlowstone    = 89;

using GeneratorPtr = std::unique_ptr<wg_generator, decltype(&wg_destroy)>;
using ChunkPtr     = std::unique_ptr<wg_chunk>;

#define WG_CHECK(cond)                                                           \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return false;                                                        \
        }                                                                        \
    } while (false)

GeneratorPtr make_generator(int64_t seed, wg_dimension dim) {
    return GeneratorPtr(wg_create(seed, dim), &wg_destroy);
}

uint8_t chunk_block(const wg_chunk& chunk, int x, int y, int z) {
    return chunk.blocks[wg_block_index(x, y, z)];
}

bool is_water(uint8_t id) { return id == kWaterFlowing || id == kWaterStill; }
bool is_lava(uint8_t id)  { return id == kLavaFlowing || id == kLavaStill; }

bool chunks_equal(const wg_chunk& a, const wg_chunk& b) {
    return a.chunk_x == b.chunk_x &&
           a.chunk_z == b.chunk_z &&
           std::memcmp(a.blocks, b.blocks, sizeof(a.blocks)) == 0 &&
           std::memcmp(a.metadata, b.metadata, sizeof(a.metadata)) == 0 &&
           std::memcmp(a.heightmap, b.heightmap, sizeof(a.heightmap)) == 0 &&
           std::memcmp(a.biome_ids, b.biome_ids, sizeof(a.biome_ids)) == 0 &&
           std::memcmp(a.temperature, b.temperature, sizeof(a.temperature)) == 0 &&
           std::memcmp(a.rainfall, b.rainfall, sizeof(a.rainfall)) == 0;
}

uint8_t window_block(const std::array<ChunkPtr, 4>& win,
                     int32_t base_cx, int32_t base_cz,
                     int32_t wx, int32_t wy, int32_t wz) {
    if (wy < 0 || wy >= WG_CHUNK_HEIGHT) return kAir;
    const int32_t rx = wx - base_cx * WG_CHUNK_WIDTH;
    const int32_t rz = wz - base_cz * WG_CHUNK_DEPTH;
    if (rx < 0 || rx >= 32 || rz < 0 || rz >= 32) return kAir;
    const size_t slot = static_cast<size_t>(((rz >= 16) ? 2 : 0) + ((rx >= 16) ? 1 : 0));
    return chunk_block(*win[slot], static_cast<int>(rx & 15), static_cast<int>(wy), static_cast<int>(rz & 15));
}

bool populate_fresh_window(const wg_generator* gen,
                           int32_t cx, int32_t cz,
                           std::array<ChunkPtr, 4>& chunks,
                           wg_populate_report* report) {
    const int32_t dx[4] = {0, 1, 0, 1};
    const int32_t dz[4] = {0, 0, 1, 1};
    wg_chunk_window win{};
    for (int i = 0; i < 4; ++i) {
        chunks[static_cast<size_t>(i)] = std::make_unique<wg_chunk>();
        WG_CHECK(wg_generate_chunk(gen, cx + dx[i], cz + dz[i], chunks[static_cast<size_t>(i)].get()));
        win.chunks[i] = chunks[static_cast<size_t>(i)].get();
    }
    WG_CHECK(wg_populate_chunk(gen, cx, cz, &win, report));
    return true;
}

bool check_heightmap_invariant(wg_chunk& chunk) {
    uint8_t orig[WG_CHUNK_AREA]{};
    std::memcpy(orig, chunk.heightmap, sizeof(orig));

    for (int z = 0; z < WG_CHUNK_DEPTH; ++z) {
        for (int x = 0; x < WG_CHUNK_WIDTH; ++x) {
            uint8_t expected = 0;
            for (int y = WG_CHUNK_HEIGHT - 1; y >= 0; --y) {
                if (chunk_block(chunk, x, y, z) != kAir) {
                    expected = static_cast<uint8_t>((y + 1 > 127) ? 127 : (y + 1));
                    break;
                }
            }
            const uint8_t actual = chunk.heightmap[wg_height_index(x, z)];
            WG_CHECK(actual <= 127);
            WG_CHECK(actual == expected);
        }
    }

    wg_recompute_heightmap(&chunk);
    WG_CHECK(std::memcmp(orig, chunk.heightmap, sizeof(orig)) == 0);
    return true;
}

bool test_bit_for_bit_determinism() {
    auto ow = make_generator(-1778832494LL, WG_DIM_OVERWORLD);
    WG_CHECK(ow != nullptr);
    auto ow_a = std::make_unique<wg_chunk>();
    auto ow_b = std::make_unique<wg_chunk>();
    WG_CHECK(wg_generate_chunk(ow.get(), 3, -5, ow_a.get()));
    WG_CHECK(wg_generate_chunk(ow.get(), 3, -5, ow_b.get()));
    WG_CHECK(chunks_equal(*ow_a, *ow_b));

    auto nether = make_generator(42LL, WG_DIM_NETHER);
    WG_CHECK(nether != nullptr);
    auto n_a = std::make_unique<wg_chunk>();
    auto n_b = std::make_unique<wg_chunk>();
    WG_CHECK(wg_generate_chunk(nether.get(), -2, 4, n_a.get()));
    WG_CHECK(wg_generate_chunk(nether.get(), -2, 4, n_b.get()));
    WG_CHECK(chunks_equal(*n_a, *n_b));
    return true;
}

bool test_overworld_base_and_spawn() {
    auto gen = make_generator(-1778832494LL, WG_DIM_OVERWORLD);
    WG_CHECK(gen != nullptr);

    bool found_water_below_sea = false;
    bool found_stone = false;
    bool found_surface = false;
    bool found_cave_pocket = false;

    auto chunk = std::make_unique<wg_chunk>();
    for (int32_t cz = -2; cz <= 2; ++cz) {
        for (int32_t cx = -2; cx <= 2; ++cx) {
            WG_CHECK(wg_generate_chunk(gen.get(), cx, cz, chunk.get()));
            WG_CHECK(check_heightmap_invariant(*chunk));

            for (int z = 0; z < WG_CHUNK_DEPTH; ++z) {
                for (int x = 0; x < WG_CHUNK_WIDTH; ++x) {
                    WG_CHECK(chunk_block(*chunk, x, 0, z) == kBedrock);

                    int top_solid_y = -1;
                    for (int y = WG_CHUNK_HEIGHT - 1; y >= 0; --y) {
                        const uint8_t b = chunk_block(*chunk, x, y, z);
                        if (top_solid_y < 0 && b != kAir) {
                            top_solid_y = y;
                            if (b == kGrass || b == kSand) found_surface = true;
                        }
                        if (b == kStone) found_stone = true;
                        if (y < WG_SEA_LEVEL && is_water(b)) found_water_below_sea = true;
                    }

                    if (top_solid_y > 58) {
                        for (int y = 5; y <= 55; ++y) {
                            if (chunk_block(*chunk, x, y, z) == kAir) found_cave_pocket = true;
                        }
                    }
                }
            }
        }
    }

    WG_CHECK(found_water_below_sea && found_stone && found_surface && found_cave_pocket);

    int32_t sx = 0, sy = 0, sz = 0;
    WG_CHECK(wg_find_spawn(gen.get(), &sx, &sy, &sz));
    WG_CHECK(sy >= WG_SEA_LEVEL && sy < WG_CHUNK_HEIGHT);
    WG_CHECK(std::strlen(wg_last_error()) == 0);

    auto nether = make_generator(42LL, WG_DIM_NETHER);
    WG_CHECK(nether != nullptr);
    WG_CHECK(!wg_find_spawn(nether.get(), &sx, &sy, &sz));
    WG_CHECK(std::strlen(wg_last_error()) > 0);
    return true;
}

bool test_nether_invariants_and_population() {
    auto gen = make_generator(42LL, WG_DIM_NETHER);
    WG_CHECK(gen != nullptr);

    bool found_netherrack = false;
    bool found_lava_below_32 = false;
    auto chunk = std::make_unique<wg_chunk>();

    for (int32_t cz = 0; cz <= 2; ++cz) {
        for (int32_t cx = 0; cx <= 2; ++cx) {
            WG_CHECK(wg_generate_chunk(gen.get(), cx, cz, chunk.get()));
            WG_CHECK(check_heightmap_invariant(*chunk));

            for (int z = 0; z < WG_CHUNK_DEPTH; ++z) {
                for (int x = 0; x < WG_CHUNK_WIDTH; ++x) {
                    WG_CHECK(chunk_block(*chunk, x, 0, z) == kBedrock);
                    WG_CHECK(chunk_block(*chunk, x, 127, z) == kBedrock);
                    for (int y = 1; y < 127; ++y) {
                        const uint8_t b = chunk_block(*chunk, x, y, z);
                        if (b == kNetherrack) found_netherrack = true;
                        if (y < WG_NETHER_LAVA_LEVEL && is_lava(b)) found_lava_below_32 = true;
                    }
                }
            }
        }
    }
    WG_CHECK(found_netherrack && found_lava_below_32);

    bool found_glowstone = false;
    bool found_fire = false;
    std::array<ChunkPtr, 4> win;
    for (int32_t cz = 0; cz <= 2; ++cz) {
        for (int32_t cx = 0; cx <= 2; ++cx) {
            WG_CHECK(populate_fresh_window(gen.get(), cx, cz, win, nullptr));
            for (const ChunkPtr& c : win) {
                for (uint8_t b : c->blocks) {
                    if (b == kGlowstone) found_glowstone = true;
                    if (b == kFire) found_fire = true;
                }
            }
        }
    }
    WG_CHECK(found_glowstone && found_fire);
    return true;
}

bool validate_dungeon_report(const std::array<ChunkPtr, 4>& win,
                             int32_t cx, int32_t cz,
                             const wg_populate_report& report,
                             bool& found_dungeon,
                             bool& found_chest_loot) {
    WG_CHECK(report.spawner_count <= WG_MAX_POPULATE_SPAWNERS);
    for (size_t i = 0; i < report.spawner_count; ++i) {
        const wg_spawner_placement& sp = report.spawners[i];
        WG_CHECK(sp.kind >= WG_SPAWNER_ZOMBIE && sp.kind <= WG_SPAWNER_SPIDER);
        WG_CHECK(window_block(win, cx, cz, sp.world_x, sp.world_y, sp.world_z) == kMobSpawner);
        found_dungeon = true;
    }

    WG_CHECK(report.chest_count <= WG_MAX_POPULATE_CHESTS);
    for (size_t i = 0; i < report.chest_count; ++i) {
        const wg_chest_placement& ch = report.chests[i];
        WG_CHECK(window_block(win, cx, cz, ch.world_x, ch.world_y, ch.world_z) == kChest);
        WG_CHECK(ch.item_count <= WG_DUNGEON_MAX_LOOT_ROLLS);
        for (size_t j = 0; j < ch.item_count; ++j) {
            WG_CHECK(ch.items[j].item_id != 0);
            WG_CHECK(ch.items[j].slot < WG_DUNGEON_CHEST_SLOTS);
            found_chest_loot = true;
        }
    }
    return true;
}

bool test_overworld_populate_invariants() {
    std::array<ChunkPtr, 4> win;
    bool found_log = false, found_leaves = false;
    bool found_coal = false, found_iron = false;
    bool found_dungeon = false, found_chest_loot = false;

    auto forest_gen = make_generator(42LL, WG_DIM_OVERWORLD);
    WG_CHECK(forest_gen != nullptr);
    for (int32_t cz = -1; cz <= 1; ++cz) {
        for (int32_t cx = -1; cx <= 1; ++cx) {
            wg_populate_report report{};
            WG_CHECK(populate_fresh_window(forest_gen.get(), cx, cz, win, &report));
            for (const ChunkPtr& c : win) {
                for (uint8_t b : c->blocks) {
                    if (b == kLog) found_log = true;
                    if (b == kLeaves) found_leaves = true;
                    if (b == kCoalOre) found_coal = true;
                    if (b == kIronOre) found_iron = true;
                }
            }
            WG_CHECK(validate_dungeon_report(win, cx, cz, report, found_dungeon, found_chest_loot));
        }
    }
    WG_CHECK(found_log && found_leaves && found_coal && found_iron);

    auto glacier_gen = make_generator(-1778832494LL, WG_DIM_OVERWORLD);
    WG_CHECK(glacier_gen != nullptr);
    for (int32_t cz = -5; cz <= -2 && !(found_dungeon && found_chest_loot); ++cz) {
        for (int32_t cx = -3; cx <= 0 && !(found_dungeon && found_chest_loot); ++cx) {
            wg_populate_report report{};
            WG_CHECK(populate_fresh_window(glacier_gen.get(), cx, cz, win, &report));
            WG_CHECK(validate_dungeon_report(win, cx, cz, report, found_dungeon, found_chest_loot));
        }
    }
    WG_CHECK(found_dungeon && found_chest_loot);
    return true;
}

bool test_multithread_lockfree_determinism() {
    auto gen_owner = make_generator(-1778832494LL, WG_DIM_OVERWORLD);
    WG_CHECK(gen_owner != nullptr);
    const wg_generator* gen = gen_owner.get();

    std::vector<ChunkPtr> ref_chunks(16);
    std::vector<ChunkPtr> mt_chunks(16);
    for (size_t i = 0; i < 16; ++i) {
        ref_chunks[i] = std::make_unique<wg_chunk>();
        mt_chunks[i] = std::make_unique<wg_chunk>();
        const int32_t cx = static_cast<int32_t>(i % 4);
        const int32_t cz = static_cast<int32_t>(i / 4);
        WG_CHECK(wg_generate_chunk(gen, cx, cz, ref_chunks[i].get()));
    }

    std::array<bool, 4> worker_ok{false, false, false, false};
    std::latch error_ready(1);
    std::latch clean_checked(1);
    std::vector<std::thread> workers;
    workers.reserve(4);

    for (size_t tid = 0; tid < 4; ++tid) {
        workers.emplace_back([&, tid]() {
            if (tid == 0) {
                if (wg_generate_chunk(gen, 0, 0, nullptr)) return;
                if (std::strlen(wg_last_error()) == 0) return;
                error_ready.count_down();
                clean_checked.wait();
            } else if (tid == 1) {
                error_ready.wait();
                if (std::strlen(wg_last_error()) != 0) return;
                clean_checked.count_down();
            }

            for (size_t k = 0; k < 4; ++k) {
                const size_t idx = tid * 4 + k;
                const int32_t cx = static_cast<int32_t>(idx % 4);
                const int32_t cz = static_cast<int32_t>(idx / 4);
                if (!wg_generate_chunk(gen, cx, cz, mt_chunks[idx].get())) return;
                if (std::strlen(wg_last_error()) != 0) return;
            }
            worker_ok[tid] = true;
        });
    }

    for (std::thread& t : workers) t.join();
    for (bool ok : worker_ok) WG_CHECK(ok);
    for (size_t i = 0; i < 16; ++i) {
        WG_CHECK(chunks_equal(*ref_chunks[i], *mt_chunks[i]));
    }
    return true;
}

} // namespace

int main() {
    struct TestEntry {
        const char* name;
        bool (*fn)();
    };
    static constexpr TestEntry kTests[] = {
        {"bit_for_bit_determinism", test_bit_for_bit_determinism},
        {"overworld_base_and_spawn", test_overworld_base_and_spawn},
        {"nether_invariants_and_population", test_nether_invariants_and_population},
        {"overworld_populate_invariants", test_overworld_populate_invariants},
        {"multithread_lockfree_determinism", test_multithread_lockfree_determinism},
    };

    for (const TestEntry& t : kTests) {
        if (!t.fn()) {
            std::fprintf(stderr, "FAILED: %s\n", t.name);
            return 1;
        }
        std::printf("PASS: %s\n", t.name);
    }
    return 0;
}
