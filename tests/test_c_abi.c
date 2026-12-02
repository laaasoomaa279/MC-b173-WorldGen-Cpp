#include "worldgen.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #cond);    \
            ++g_failures;                                                        \
        }                                                                        \
    } while (0)

#define CHECK_ERR(substr)                                                        \
    do {                                                                         \
        const char* err_ = wg_last_error();                                      \
        CHECK(err_ != NULL && err_[0] != '\0' && strstr(err_, (substr)) != NULL); \
    } while (0)

typedef void (*wg_fn_ptr)(void);

struct wg_abi_table {
    const char*   (*last_error)(void);
    wg_generator* (*create)(int64_t, wg_dimension);
    void          (*destroy)(wg_generator*);
    int64_t       (*get_seed)(const wg_generator*);
    wg_dimension  (*get_dimension)(const wg_generator*);
    void          (*rng_seed)(wg_java_rng*, int64_t);
    int32_t       (*rng_next_int)(wg_java_rng*);
    int32_t       (*rng_next_int_bound)(wg_java_rng*, int32_t);
    int64_t       (*rng_next_long)(wg_java_rng*);
    float         (*rng_next_float)(wg_java_rng*);
    double        (*rng_next_double)(wg_java_rng*);
    double        (*rng_next_gaussian)(wg_java_rng*);
    bool          (*sample_climate)(const wg_generator*, int32_t, int32_t, wg_climate_sample*);
    bool          (*generate_biome_map)(const wg_generator*, int32_t, int32_t, uint8_t*, float*, float*);
    const char*   (*biome_name)(wg_biome);
    wg_weather    (*biome_weather)(wg_biome);
    bool          (*generate_chunk)(const wg_generator*, int32_t, int32_t, wg_chunk*);
    void          (*recompute_heightmap)(wg_chunk*);
    bool          (*find_spawn)(const wg_generator*, int32_t*, int32_t*, int32_t*);
    bool          (*populate_chunk)(const wg_generator*, int32_t, int32_t, wg_chunk_window*, wg_populate_report*);
    size_t        (*block_index)(int, int, int);
    size_t        (*height_index)(int, int);
    uint8_t       (*nibble_get)(const uint8_t*, int, int, int);
    void          (*nibble_set)(uint8_t*, int, int, int, uint8_t);
};

_Static_assert(sizeof(struct wg_abi_table) == 24u * sizeof(wg_fn_ptr),
               "expected 24 wg_* ABI functions");

static void test_abi_symbol_table(void) {
    const struct wg_abi_table abi = {
        wg_last_error, wg_create, wg_destroy, wg_get_seed, wg_get_dimension,
        wg_rng_seed, wg_rng_next_int, wg_rng_next_int_bound, wg_rng_next_long,
        wg_rng_next_float, wg_rng_next_double, wg_rng_next_gaussian,
        wg_sample_climate, wg_generate_biome_map, wg_biome_name, wg_biome_weather,
        wg_generate_chunk, wg_recompute_heightmap, wg_find_spawn, wg_populate_chunk,
        wg_block_index, wg_height_index, wg_nibble_get, wg_nibble_set
    };
    CHECK(abi.last_error != NULL && abi.create != NULL && abi.destroy != NULL);
    CHECK(abi.get_seed != NULL && abi.get_dimension != NULL && abi.rng_seed != NULL);
    CHECK(abi.rng_next_int != NULL && abi.rng_next_int_bound != NULL && abi.rng_next_long != NULL);
    CHECK(abi.rng_next_float != NULL && abi.rng_next_double != NULL && abi.rng_next_gaussian != NULL);
    CHECK(abi.sample_climate != NULL && abi.generate_biome_map != NULL && abi.biome_name != NULL);
    CHECK(abi.biome_weather != NULL && abi.generate_chunk != NULL && abi.recompute_heightmap != NULL);
    CHECK(abi.find_spawn != NULL && abi.populate_chunk != NULL && abi.block_index != NULL);
    CHECK(abi.height_index != NULL && abi.nibble_get != NULL && abi.nibble_set != NULL);
}

static void test_lifecycle_and_rng_edges(void) {
    wg_destroy(NULL);
    CHECK(wg_get_seed(NULL) == 0);
    CHECK(wg_get_dimension(NULL) == WG_DIM_OVERWORLD);
    wg_recompute_heightmap(NULL);

    CHECK(wg_create(123, (wg_dimension)99) == NULL);
    CHECK_ERR("wg_create");

    wg_generator* ow = wg_create(-123456789LL, WG_DIM_OVERWORLD);
    CHECK(ow != NULL);
    if (ow) {
        CHECK(wg_get_seed(ow) == -123456789LL);
        CHECK(wg_get_dimension(ow) == WG_DIM_OVERWORLD);
        CHECK(wg_last_error()[0] == '\0');
        wg_destroy(ow);
    }

    wg_rng_seed(NULL, 123);
    CHECK_ERR("wg_rng_seed");
    CHECK(wg_rng_next_int(NULL) == 0);
    CHECK_ERR("wg_rng_next_int");
    CHECK(wg_rng_next_int_bound(NULL, 10) == 0);
    CHECK_ERR("wg_rng_next_int_bound");
    CHECK(wg_rng_next_long(NULL) == 0);
    CHECK_ERR("wg_rng_next_long");
    CHECK(wg_rng_next_float(NULL) == 0.0f);
    CHECK_ERR("wg_rng_next_float");
    CHECK(wg_rng_next_double(NULL) == 0.0);
    CHECK_ERR("wg_rng_next_double");
    CHECK(wg_rng_next_gaussian(NULL) == 0.0);
    CHECK_ERR("wg_rng_next_gaussian");

    wg_java_rng rng;
    wg_rng_seed(&rng, 987654321LL);
    CHECK(wg_rng_next_int_bound(&rng, 0) == 0);
    CHECK_ERR("wg_rng_next_int_bound");
    CHECK(wg_rng_next_int_bound(&rng, -5) == 0);
    CHECK_ERR("wg_rng_next_int_bound");
    CHECK(wg_rng_next_int_bound(&rng, 1) == 0);
    const float f = wg_rng_next_float(&rng);
    const double d = wg_rng_next_double(&rng);
    const double g = wg_rng_next_gaussian(&rng);
    CHECK(f >= 0.0f && f < 1.0f && d >= 0.0 && d < 1.0 && g == g);
    (void)wg_rng_next_int(&rng);
    (void)wg_rng_next_long(&rng);
}

static void test_climate_and_biomes(const wg_generator* gen) {
    wg_climate_sample sample;
    CHECK(!wg_sample_climate(NULL, 0, 0, &sample));
    CHECK_ERR("wg_sample_climate");
    CHECK(!wg_sample_climate(gen, 0, 0, NULL));
    CHECK_ERR("wg_sample_climate");
    CHECK(wg_sample_climate(gen, 16, -32, &sample));
    CHECK(sample.biome >= 0 && sample.biome < WG_BIOME_COUNT);
    CHECK(sample.temperature >= 0.0f && sample.temperature <= 1.0f);
    CHECK(sample.rainfall >= 0.0f && sample.rainfall <= 1.0f);

    uint8_t biomes[WG_CHUNK_AREA];
    CHECK(!wg_generate_biome_map(NULL, 0, 0, biomes, NULL, NULL));
    CHECK_ERR("wg_generate_biome_map");
    CHECK(wg_generate_biome_map(gen, 0, 0, NULL, NULL, NULL));
    CHECK(wg_generate_biome_map(gen, 0, 0, biomes, NULL, NULL));

    CHECK(strcmp(wg_biome_name((wg_biome)-1), "") == 0);
    CHECK(strcmp(wg_biome_name(WG_BIOME_COUNT), "") == 0);
    for (int i = 0; i < (int)WG_BIOME_COUNT; ++i) {
        const char* name = wg_biome_name((wg_biome)i);
        CHECK(name != NULL && name[0] != '\0');
    }

    CHECK(wg_biome_weather(WG_BIOME_DESERT) == WG_WEATHER_DRY);
    CHECK(wg_biome_weather(WG_BIOME_ICE_DESERT) == WG_WEATHER_DRY);
    CHECK(wg_biome_weather(WG_BIOME_SAVANNA) == WG_WEATHER_DRY);
    CHECK(wg_biome_weather(WG_BIOME_HELL) == WG_WEATHER_DRY);
    CHECK(wg_biome_weather(WG_BIOME_RAINFOREST) == WG_WEATHER_RAIN);
    CHECK(wg_biome_weather(WG_BIOME_FOREST) == WG_WEATHER_RAIN);
    CHECK(wg_biome_weather(WG_BIOME_PLAINS) == WG_WEATHER_RAIN);
    CHECK(wg_biome_weather(WG_BIOME_TAIGA) == WG_WEATHER_SNOW);
    CHECK(wg_biome_weather(WG_BIOME_TUNDRA) == WG_WEATHER_SNOW);
    CHECK(wg_biome_weather((wg_biome)-1) == WG_WEATHER_DRY);
    CHECK(wg_biome_weather(WG_BIOME_COUNT) == WG_WEATHER_DRY);
}

static void test_chunk_spawn_populate_and_nibbles(const wg_generator* ow, const wg_generator* nether) {
    wg_chunk* chunks = (wg_chunk*)calloc(4u, sizeof(wg_chunk));
    CHECK(chunks != NULL);
    if (!chunks) {
        return;
    }

    CHECK(!wg_generate_chunk(NULL, 0, 0, &chunks[0]));
    CHECK_ERR("wg_generate_chunk");
    CHECK(!wg_generate_chunk(ow, 0, 0, NULL));
    CHECK_ERR("wg_generate_chunk");

    int32_t sx = 0, sy = 0, sz = 0;
    CHECK(!wg_find_spawn(NULL, &sx, &sy, &sz));
    CHECK_ERR("wg_find_spawn");
    CHECK(!wg_find_spawn(ow, NULL, &sy, &sz));
    CHECK_ERR("wg_find_spawn");
    CHECK(!wg_find_spawn(ow, &sx, NULL, &sz));
    CHECK_ERR("wg_find_spawn");
    CHECK(!wg_find_spawn(ow, &sx, &sy, NULL));
    CHECK_ERR("wg_find_spawn");
    CHECK(!wg_find_spawn(nether, &sx, &sy, &sz));
    CHECK_ERR("wg_find_spawn");

    wg_chunk_window win = { { &chunks[0], &chunks[1], &chunks[2], &chunks[3] } };
    CHECK(!wg_populate_chunk(NULL, 0, 0, &win, NULL));
    CHECK_ERR("wg_populate_chunk");
    CHECK(!wg_populate_chunk(ow, 0, 0, NULL, NULL));
    CHECK_ERR("wg_populate_chunk");

    CHECK(wg_generate_chunk(ow, 0, 0, &chunks[0]));
    CHECK(wg_generate_chunk(ow, 1, 0, &chunks[1]));
    CHECK(wg_generate_chunk(ow, 0, 1, &chunks[2]));
    CHECK(wg_generate_chunk(ow, 1, 1, &chunks[3]));

    win.chunks[2] = NULL;
    CHECK(!wg_populate_chunk(ow, 0, 0, &win, NULL));
    CHECK_ERR("wg_populate_chunk");
    win.chunks[2] = &chunks[2];

    chunks[3].chunk_x = 99;
    CHECK(!wg_populate_chunk(ow, 0, 0, &win, NULL));
    CHECK_ERR("wg_populate_chunk");
    chunks[3].chunk_x = 1;

    chunks[0].chunk_z = -99;
    CHECK(!wg_populate_chunk(ow, 0, 0, &win, NULL));
    CHECK_ERR("wg_populate_chunk");
    chunks[0].chunk_z = 0;

    CHECK(wg_populate_chunk(ow, 0, 0, &win, NULL));
    CHECK(wg_last_error()[0] == '\0');
    wg_recompute_heightmap(&chunks[0]);
    free(chunks);

    CHECK(wg_block_index(0, 0, 0) == 0u);
    CHECK(wg_block_index(1, 5, 2) == (size_t)((1 * 16 + 2) * 128 + 5));
    CHECK(wg_height_index(0, 0) == 0u);
    CHECK(wg_height_index(3, 4) == (size_t)(4 * 16 + 3));

    CHECK(wg_nibble_get(NULL, 0, 0, 0) == 0u);
    wg_nibble_set(NULL, 0, 0, 0, 5u);

    uint8_t nibbles[WG_CHUNK_NIBBLE_SIZE];
    memset(nibbles, 0x5Au, sizeof(nibbles));
    CHECK(wg_nibble_get(nibbles, -1, 0, 0) == 0u);
    CHECK(wg_nibble_get(nibbles, 0, 128, 0) == 0u);
    CHECK(wg_nibble_get(nibbles, 0, 0, 16) == 0u);
    wg_nibble_set(nibbles, -1, 128, 16, 0x0Fu);
    for (size_t i = 0; i < sizeof(nibbles); ++i) {
        CHECK(nibbles[i] == 0x5Au);
    }
    memset(nibbles, 0, sizeof(nibbles));
    wg_nibble_set(nibbles, 3, 4, 5, 0xFAu);
    wg_nibble_set(nibbles, 3, 5, 5, 0x05u);
    CHECK(wg_nibble_get(nibbles, 3, 4, 5) == 0x0Au);
    CHECK(wg_nibble_get(nibbles, 3, 5, 5) == 0x05u);
}

int main(void) {
    test_abi_symbol_table();
    test_lifecycle_and_rng_edges();

    wg_generator* ow = wg_create(1337LL, WG_DIM_OVERWORLD);
    wg_generator* nether = wg_create(1337LL, WG_DIM_NETHER);
    CHECK(ow != NULL && nether != NULL);
    if (ow && nether) {
        CHECK(wg_get_dimension(nether) == WG_DIM_NETHER);
        test_climate_and_biomes(ow);
        test_chunk_spawn_populate_and_nibbles(ow, nether);
    }
    wg_destroy(ow);
    wg_destroy(nether);

    if (g_failures != 0) {
        fprintf(stderr, "test_c_abi: %d failure(s)\n", g_failures);
        return 1;
    }
    printf("test_c_abi: all checks passed\n");
    return 0;
}
