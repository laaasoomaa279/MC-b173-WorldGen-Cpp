#include "worldgen.h"

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <memory>

namespace {

int g_failures = 0;

void report_fail(const char* expr, int line) {
    std::fprintf(stderr, "FAIL [test_noise_climate.cpp:%d]: %s\n", line, expr);
    ++g_failures;
}

#define CHECK(cond)                                \
    do {                                           \
        if (!(cond)) {                             \
            report_fail(#cond, __LINE__);          \
        }                                          \
    } while (false)

struct RngVector {
    int64_t seed;
    std::array<int32_t, 4> next_int;
    std::array<int32_t, 4> next_int_16;
    std::array<int32_t, 4> next_int_100;
    std::array<int64_t, 3> next_long;
    std::array<uint32_t, 3> next_float_bits;
    std::array<uint64_t, 3> next_double_bits;
    std::array<uint64_t, 4> next_gaussian_bits;
};

constexpr std::array<RngVector, 3> kRngVectors = {{
    {
        0LL,
        {-1155484576, -723955400, 1033096058, -1690734402},
        {11, 13, 3, 9},
        {60, 48, 29, 47},
        {-4962768465676381896LL, 4437113781045784766LL, -6688467811848818630LL},
        {0x3F3B20B4u, 0x3F54D951u, 0x3E764F2Cu},
        {0x3FE764168EA6CA89ULL, 0x3FCEC9E5B3672E14ULL, 0x3FE465B93A78EF81ULL},
        {0x3FE9AE59D1D6F861ULL, 0xBFECD9772EB2E0C8ULL, 0x4000A5B9CCA3A4B8ULL, 0x3FE870CF65026A96ULL},
    },
    {
        42LL,
        {-1170105035, 234785527, -1360544799, 205897768},
        {11, 0, 10, 0},
        {30, 63, 48, 84},
        {-5025562857975149833LL, -5843495416241995736LL, 5694868678511409995LL},
        {0x3F3A419Du, 0x3D5FE8A0u, 0x3F2EE7BBu},
        {0x3FE74833A06FF457ULL, 0x3FE5DCF778622E01ULL, 0x3FD3C20F3F12BBB4ULL},
        {0x3FF2453E82115D86ULL, 0x3FED6BCA38120847ULL, 0xBFEE654EB7A040C2ULL, 0xBFF1B63B72513280ULL},
    },
    {
        -1778832494LL,
        {62888047, 1186776523, 728984422, 4880509},
        {0, 4, 2, 0},
        {23, 61, 11, 54},
        {270102106361087435LL, 3130964251788343421LL, 2686171112885336501LL},
        {0x3C6FE600u, 0x3E8D798Au, 0x3E2DCDACu},
        {0x3F8DFCC28D798B80ULL, 0x3FC5B9B5A0094F0CULL, 0x3FC2A39925AE4734ULL},
        {0xBFCDD2C004F67BD6ULL, 0xBFCC26DEE51700C7ULL, 0xBFE22FD167DE6107ULL, 0xBFBD66F6ADEAFF55ULL},
    },
}};

uint64_t ulp_diff_u64(uint64_t a, uint64_t b) {
    return (a > b) ? (a - b) : (b - a);
}

void test_java_rng() {
    wg_java_rng rng{};

    for (const RngVector& vec : kRngVectors) {
        wg_rng_seed(&rng, vec.seed);
        for (size_t i = 0; i < vec.next_int.size(); ++i) {
            CHECK(wg_rng_next_int(&rng) == vec.next_int[i]);
        }

        wg_rng_seed(&rng, vec.seed);
        for (size_t i = 0; i < vec.next_int_16.size(); ++i) {
            const int32_t v = wg_rng_next_int_bound(&rng, 16);
            CHECK(v >= 0 && v < 16);
            CHECK(v == vec.next_int_16[i]);
        }

        wg_rng_seed(&rng, vec.seed);
        for (size_t i = 0; i < vec.next_int_100.size(); ++i) {
            const int32_t v = wg_rng_next_int_bound(&rng, 100);
            CHECK(v >= 0 && v < 100);
            CHECK(v == vec.next_int_100[i]);
        }

        wg_rng_seed(&rng, vec.seed);
        for (size_t i = 0; i < vec.next_long.size(); ++i) {
            CHECK(wg_rng_next_long(&rng) == vec.next_long[i]);
        }

        wg_rng_seed(&rng, vec.seed);
        for (size_t i = 0; i < vec.next_float_bits.size(); ++i) {
            const float f = wg_rng_next_float(&rng);
            CHECK(f >= 0.0f && f < 1.0f);
            CHECK(std::bit_cast<uint32_t>(f) == vec.next_float_bits[i]);
        }

        wg_rng_seed(&rng, vec.seed);
        for (size_t i = 0; i < vec.next_double_bits.size(); ++i) {
            const double d = wg_rng_next_double(&rng);
            CHECK(d >= 0.0 && d < 1.0);
            CHECK(std::bit_cast<uint64_t>(d) == vec.next_double_bits[i]);
        }

        wg_rng_seed(&rng, vec.seed);
        for (size_t i = 0; i < vec.next_gaussian_bits.size(); ++i) {
            const double g = wg_rng_next_gaussian(&rng);
            const uint64_t bits = std::bit_cast<uint64_t>(g);
            CHECK(std::isfinite(g));
            CHECK(ulp_diff_u64(bits, vec.next_gaussian_bits[i]) <= 2ULL);
        }
    }

    // Edge cases: re-seeding clears cached Gaussian, invalid bounds return 0.
    wg_rng_seed(&rng, 42LL);
    (void)wg_rng_next_gaussian(&rng);
    CHECK(rng.has_next_gaussian);
    wg_rng_seed(&rng, 42LL);
    CHECK(!rng.has_next_gaussian);
    CHECK(ulp_diff_u64(std::bit_cast<uint64_t>(wg_rng_next_gaussian(&rng)),
                       kRngVectors[1].next_gaussian_bits[0]) <= 2ULL);

    CHECK(wg_rng_next_int_bound(&rng, 0) == 0);
    CHECK(wg_rng_next_int_bound(&rng, -17) == 0);
    CHECK(wg_rng_next_int_bound(&rng, std::numeric_limits<int32_t>::min()) == 0);
}

void test_biome_metadata() {
    for (int i = 0; i < WG_BIOME_COUNT; ++i) {
        const auto b = static_cast<wg_biome>(i);
        const char* name = wg_biome_name(b);
        CHECK(name != nullptr && name[0] != '\0');
    }
    CHECK(wg_biome_name(static_cast<wg_biome>(-1))[0] == '\0');
    CHECK(wg_biome_name(WG_BIOME_COUNT)[0] == '\0');

    CHECK(wg_biome_weather(WG_BIOME_DESERT) == WG_WEATHER_DRY);
    CHECK(wg_biome_weather(WG_BIOME_ICE_DESERT) == WG_WEATHER_DRY);
    CHECK(wg_biome_weather(WG_BIOME_SAVANNA) == WG_WEATHER_DRY);
    CHECK(wg_biome_weather(WG_BIOME_HELL) == WG_WEATHER_DRY);
    CHECK(wg_biome_weather(WG_BIOME_TAIGA) == WG_WEATHER_SNOW);
    CHECK(wg_biome_weather(WG_BIOME_TUNDRA) == WG_WEATHER_SNOW);
    CHECK(wg_biome_weather(WG_BIOME_FOREST) == WG_WEATHER_RAIN);
    CHECK(wg_biome_weather(WG_BIOME_RAINFOREST) == WG_WEATHER_RAIN);
}

void test_overworld_climate(int64_t seed) {
    wg_generator* gen = wg_create(seed, WG_DIM_OVERWORLD);
    CHECK(gen != nullptr);
    if (!gen) return;

    std::array<bool, WG_BIOME_COUNT> seen{};
    uint8_t biomes[WG_CHUNK_AREA]{};
    float temps[WG_CHUNK_AREA]{};
    float rains[WG_CHUNK_AREA]{};

    // Sample chunk maps across a wide Overworld region and verify ZX match with wg_sample_climate.
    for (int32_t cx = -48; cx <= 48; cx += 12) {
        for (int32_t cz = -48; cz <= 48; cz += 12) {
            CHECK(wg_generate_biome_map(gen, cx, cz, biomes, temps, rains));

            for (int z = 0; z < WG_CHUNK_DEPTH; ++z) {
                for (int x = 0; x < WG_CHUNK_WIDTH; ++x) {
                    const size_t idx = wg_height_index(x, z);
                    CHECK(idx == static_cast<size_t>(z * WG_CHUNK_WIDTH + x));
                    CHECK(biomes[idx] <= static_cast<uint8_t>(WG_BIOME_TUNDRA));
                    CHECK(std::isfinite(temps[idx]) && temps[idx] >= 0.0f && temps[idx] <= 1.0f);
                    CHECK(std::isfinite(rains[idx]) && rains[idx] >= 0.0f && rains[idx] <= 1.0f);
                    seen[biomes[idx]] = true;

                    if ((x == 0 || x == 9 || x == 15) && (z == 0 || z == 7 || z == 15)) {
                        wg_climate_sample sample{};
                        const int32_t wx = cx * WG_CHUNK_WIDTH + x;
                        const int32_t wz = cz * WG_CHUNK_DEPTH + z;
                        CHECK(wg_sample_climate(gen, wx, wz, &sample));
                        CHECK(static_cast<uint8_t>(sample.biome) == biomes[idx]);
                        CHECK(sample.temperature == temps[idx]);
                        CHECK(sample.rainfall == rains[idx]);
                    }
                }
            }
        }
    }

    // Coarse wider sweep for biome diversity across thousands of blocks.
    for (int32_t wx = -4096; wx <= 4096; wx += 128) {
        for (int32_t wz = -4096; wz <= 4096; wz += 128) {
            wg_climate_sample sample{};
            CHECK(wg_sample_climate(gen, wx, wz, &sample));
            CHECK(sample.biome >= WG_BIOME_RAINFOREST && sample.biome <= WG_BIOME_TUNDRA);
            CHECK(std::isfinite(sample.temperature) && sample.temperature >= 0.0f && sample.temperature <= 1.0f);
            CHECK(std::isfinite(sample.rainfall) && sample.rainfall >= 0.0f && sample.rainfall <= 1.0f);
            seen[static_cast<size_t>(sample.biome)] = true;
        }
    }

    int distinct_count = 0;
    for (int i = 0; i <= static_cast<int>(WG_BIOME_TUNDRA); ++i) {
        if (seen[static_cast<size_t>(i)]) {
            ++distinct_count;
        }
    }
    CHECK(!seen[WG_BIOME_HELL]);
    CHECK(distinct_count >= 6);

    // Partial NULL outputs in wg_generate_biome_map must succeed and match full output.
    uint8_t biomes_only[WG_CHUNK_AREA]{};
    float temps_only[WG_CHUNK_AREA]{};
    float rains_only[WG_CHUNK_AREA]{};
    CHECK(wg_generate_biome_map(gen, 3, -5, biomes, temps, rains));
    CHECK(wg_generate_biome_map(gen, 3, -5, biomes_only, nullptr, nullptr));
    CHECK(wg_generate_biome_map(gen, 3, -5, nullptr, temps_only, nullptr));
    CHECK(wg_generate_biome_map(gen, 3, -5, nullptr, nullptr, rains_only));
    for (size_t i = 0; i < WG_CHUNK_AREA; ++i) {
        CHECK(biomes_only[i] == biomes[i]);
        CHECK(temps_only[i] == temps[i]);
        CHECK(rains_only[i] == rains[i]);
    }

    wg_destroy(gen);
}

void test_nether_climate() {
    wg_generator* gen = wg_create(-1778832494LL, WG_DIM_NETHER);
    CHECK(gen != nullptr);
    if (!gen) return;

    const std::array<int32_t, 4> coords = {0, 13, -77, 1024};
    for (int32_t wx : coords) {
        for (int32_t wz : coords) {
            wg_climate_sample sample{};
            CHECK(wg_sample_climate(gen, wx, wz, &sample));
            CHECK(sample.biome == WG_BIOME_HELL);
            CHECK(sample.temperature == 1.0f);
            CHECK(sample.rainfall == 0.0f);
        }
    }

    uint8_t biomes[WG_CHUNK_AREA]{};
    float temps[WG_CHUNK_AREA]{};
    float rains[WG_CHUNK_AREA]{};
    CHECK(wg_generate_biome_map(gen, -10, 25, biomes, temps, rains));
    for (size_t i = 0; i < WG_CHUNK_AREA; ++i) {
        CHECK(biomes[i] == static_cast<uint8_t>(WG_BIOME_HELL));
        CHECK(temps[i] == 1.0f);
        CHECK(rains[i] == 0.0f);
    }

    wg_destroy(gen);
}

void validate_overworld_chunk_invariants(const wg_chunk& chunk, int32_t expected_cx, int32_t expected_cz) {
    CHECK(chunk.chunk_x == expected_cx);
    CHECK(chunk.chunk_z == expected_cz);

    for (int z = 0; z < WG_CHUNK_DEPTH; ++z) {
        for (int x = 0; x < WG_CHUNK_WIDTH; ++x) {
            const size_t cidx = wg_height_index(x, z);
            CHECK(chunk.biome_ids[cidx] <= static_cast<uint8_t>(WG_BIOME_TUNDRA));
            CHECK(std::isfinite(chunk.temperature[cidx]) && chunk.temperature[cidx] >= 0.0f && chunk.temperature[cidx] <= 1.0f);
            CHECK(std::isfinite(chunk.rainfall[cidx]) && chunk.rainfall[cidx] >= 0.0f && chunk.rainfall[cidx] <= 1.0f);
            CHECK(chunk.heightmap[cidx] <= 127);

            // Bedrock exists at y = 0.
            CHECK(chunk.blocks[wg_block_index(x, 0, z)] == 7);

            // Heightmap matches highest non-air block + 1 (clamped 0..127).
            uint8_t expected_hm = 0;
            for (int y = WG_CHUNK_HEIGHT - 1; y >= 0; --y) {
                const uint8_t bid = chunk.blocks[wg_block_index(x, y, z)];
                CHECK(bid <= 95);
                if (expected_hm == 0 && bid != 0) {
                    expected_hm = static_cast<uint8_t>(y >= 127 ? 127 : y + 1);
                }
            }
            CHECK(chunk.heightmap[cidx] == expected_hm);
        }
    }
}

int count_high_wall_columns(const wg_chunk& chunk, int x_start, int x_end, uint8_t& out_max_hm) {
    int count = 0;
    out_max_hm = 0;
    for (int z = 0; z < WG_CHUNK_DEPTH; ++z) {
        for (int x = x_start; x < x_end; ++x) {
            const uint8_t hm = chunk.heightmap[wg_height_index(x, z)];
            if (hm > out_max_hm) out_max_hm = hm;
            if (hm >= 100) {
                for (int y = 100; y < WG_CHUNK_HEIGHT; ++y) {
                    const uint8_t b = chunk.blocks[wg_block_index(x, y, z)];
                    if (b != 0 && b != 8 && b != 9) {
                        ++count;
                        break;
                    }
                }
            }
        }
    }
    return count;
}

void test_far_lands() {
    for (int64_t seed : {-1778832494LL, 0LL}) {
        wg_generator* gen = wg_create(seed, WG_DIM_OVERWORLD);
        CHECK(gen != nullptr);
        if (!gen) continue;

        auto c_origin = std::make_unique<wg_chunk>();
        auto c_prev   = std::make_unique<wg_chunk>();
        auto c_before = std::make_unique<wg_chunk>();
        auto c_edge   = std::make_unique<wg_chunk>();
        auto c_beyond = std::make_unique<wg_chunk>();

        CHECK(wg_generate_chunk(gen, 0, 0, c_origin.get()));
        CHECK(wg_generate_chunk(gen, 784425, 0, c_prev.get()));
        CHECK(wg_generate_chunk(gen, 784426, 0, c_before.get()));
        CHECK(wg_generate_chunk(gen, 784427, 0, c_edge.get()));
        CHECK(wg_generate_chunk(gen, 784428, 0, c_beyond.get()));

        validate_overworld_chunk_invariants(*c_origin, 0, 0);
        validate_overworld_chunk_invariants(*c_prev, 784425, 0);
        validate_overworld_chunk_invariants(*c_before, 784426, 0);
        validate_overworld_chunk_invariants(*c_edge, 784427, 0);
        validate_overworld_chunk_invariants(*c_beyond, 784428, 0);

        uint8_t prev_max_hm = 0;
        const int prev_high = count_high_wall_columns(*c_prev, 0, WG_CHUNK_WIDTH, prev_max_hm);
        CHECK(prev_max_hm < 100);
        CHECK(prev_high == 0);

        // Chunk (784426, 0) spans X = 12,550,816..12,550,831, crossing WG_FAR_LANDS_START (12,550,821) at x = 5.
        uint8_t pre_wall_hm = 0;
        const int pre_wall_high = count_high_wall_columns(*c_before, 0, 5, pre_wall_hm);
        uint8_t post_wall_hm = 0;
        const int post_wall_high = count_high_wall_columns(*c_before, 5, WG_CHUNK_WIDTH, post_wall_hm);
        CHECK(pre_wall_hm < 100 && pre_wall_high == 0);
        CHECK(post_wall_hm >= 100 && post_wall_high > 0);

        // Chunk (784427, 0) is inside the Far Lands wall (X = 12,550,832..12,550,847).
        uint8_t edge_max_hm = 0;
        const int edge_high = count_high_wall_columns(*c_edge, 5, WG_CHUNK_WIDTH, edge_max_hm);
        CHECK(edge_max_hm >= 100);
        CHECK(edge_high > 0);

        wg_destroy(gen);
    }
}

} // namespace

int main() {
    test_java_rng();
    test_biome_metadata();
    test_overworld_climate(-1778832494LL);
    test_overworld_climate(42LL);
    test_nether_climate();
    test_far_lands();

    if (g_failures != 0) {
        std::fprintf(stderr, "test_noise_climate: %d failure(s)\n", g_failures);
        return 1;
    }
    std::printf("test_noise_climate: ALL PASSED\n");
    return 0;
}
