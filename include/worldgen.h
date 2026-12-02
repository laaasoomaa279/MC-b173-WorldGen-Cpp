#ifndef WORLDGEN_H
#define WORLDGEN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
We made this header file to serve as a clean, zero-dependency computational boundary for Minecraft Beta 1.7.3 world generation
Everything inside src/ is written in C++20 from scratch
Also... this file exposes a pure C11 ABI with no links to Registry, Storage, Assets, or any third-party libraries
WorldGen does not know about NBT, .mcr files, lighting propagation, fluid ticks, or physics... it simply takes a seed and chunk coordinates, fills caller-owned raw arrays, and stays 100% immutable and lock-free thread-safe once created

The prefix wg_ stands for "WorldGen," acting as a uniform namespace to prevent symbol collisions...

We hope you find this file useful, whether in the context of this repository or for the game in general... Thank you
*/

enum {
    WG_CHUNK_WIDTH             = 16,
    WG_CHUNK_HEIGHT            = 128,
    WG_CHUNK_DEPTH             = 16,
    WG_CHUNK_BLOCKS_SIZE       = 32768,    // 16 * 128 * 16 in XZY order: (x * 16 + z) * 128 + y
    WG_CHUNK_NIBBLE_SIZE       = 16384,    // 4-bit metadata nibbles (even y -> low 4 bits, odd y -> high 4 bits)
    WG_CHUNK_AREA              = 256,      // 16 * 16 in ZX order: z * 16 + x
    WG_SEA_LEVEL               = 64,       // Overworld water fills up to y <= 63
    WG_NETHER_LAVA_LEVEL       = 32,       // Nether lava fills up to y <= 31
    WG_FAR_LANDS_START         = 12550821, // Exact coordinate where Beta 1.7.3 octave noise overflows int32
    WG_DUNGEON_CHEST_SLOTS     = 27,       // Standard single chest capacity in b1.7.3
    WG_DUNGEON_MAX_LOOT_ROLLS  = 8,        // Up to 8 loot rolls per dungeon chest
    WG_MAX_POPULATE_SPAWNERS   = 16,       // Max dungeon spawners recorded per 2x2 populate call
    WG_MAX_POPULATE_CHESTS     = 32        // Max dungeon chests recorded per 2x2 populate call
};

typedef struct wg_generator wg_generator; // <- opaque immutable generator handle (lock-free thread-safe across workers)

typedef enum wg_dimension {
    WG_DIM_NETHER    = -1,
    WG_DIM_OVERWORLD = 0
} wg_dimension;

typedef enum wg_biome {
    WG_BIOME_RAINFOREST      = 0,
    WG_BIOME_SWAMPLAND       = 1,
    WG_BIOME_SEASONAL_FOREST = 2,
    WG_BIOME_FOREST          = 3,
    WG_BIOME_SAVANNA         = 4,
    WG_BIOME_SHRUBLAND       = 5,
    WG_BIOME_TAIGA           = 6,
    WG_BIOME_DESERT          = 7,
    WG_BIOME_PLAINS          = 8,
    WG_BIOME_ICE_DESERT      = 9,
    WG_BIOME_TUNDRA          = 10,
    WG_BIOME_HELL            = 11,
    WG_BIOME_COUNT           = 12
} wg_biome;

typedef enum wg_weather {
    WG_WEATHER_DRY  = 0, // Desert, Ice Desert, Savanna, Hell
    WG_WEATHER_RAIN = 1, // Temperate / humid biomes
    WG_WEATHER_SNOW = 2  // Taiga, Tundra
} wg_weather;

typedef enum wg_spawner_kind {
    WG_SPAWNER_ZOMBIE   = 0,
    WG_SPAWNER_SKELETON = 1,
    WG_SPAWNER_SPIDER   = 2
} wg_spawner_kind;

typedef struct wg_java_rng {
    uint64_t seed;          // 48-bit internal LCG state
    double   next_gaussian;
    bool     has_next_gaussian;
} wg_java_rng;

typedef struct wg_climate_sample {
    wg_biome biome;
    float    temperature; // Clamped [0.0f .. 1.0f]
    float    rainfall;    // Clamped [0.0f .. 1.0f]
} wg_climate_sample;

typedef struct wg_chunk {
    int32_t chunk_x;
    int32_t chunk_z;
    uint8_t blocks[WG_CHUNK_BLOCKS_SIZE];      // XZY order: (x * 16 + z) * 128 + y
    uint8_t metadata[WG_CHUNK_NIBBLE_SIZE];    // 4-bit block metadata nibbles
    uint8_t heightmap[WG_CHUNK_AREA];          // ZX order: z * 16 + x (highest non-air y + 1, clamped 0..127)
    uint8_t biome_ids[WG_CHUNK_AREA];          // ZX order: wg_biome values (0..11)
    float   temperature[WG_CHUNK_AREA];        // ZX order: [0.0f .. 1.0f] for grass/foliage tinting
    float   rainfall[WG_CHUNK_AREA];           // ZX order: [0.0f .. 1.0f] for grass/foliage tinting
} wg_chunk;

typedef struct wg_chunk_window {
    wg_chunk* chunks[4]; // [0]=(cx,cz), [1]=(cx+1,cz), [2]=(cx,cz+1), [3]=(cx+1,cz+1) for (+8,+8) b1.7.3 decoration
} wg_chunk_window;

typedef struct wg_loot_item {
    uint16_t item_id;
    int16_t  meta;
    uint8_t  count;
    uint8_t  slot;
} wg_loot_item;

typedef struct wg_spawner_placement {
    int32_t         world_x;
    int32_t         world_y;
    int32_t         world_z;
    wg_spawner_kind kind;
} wg_spawner_placement;

typedef struct wg_chest_placement {
    int32_t      world_x;
    int32_t      world_y;
    int32_t      world_z;
    wg_loot_item items[WG_DUNGEON_MAX_LOOT_ROLLS];
    size_t       item_count;
} wg_chest_placement;

typedef struct wg_populate_report {
    wg_spawner_placement spawners[WG_MAX_POPULATE_SPAWNERS];
    size_t               spawner_count;
    wg_chest_placement   chests[WG_MAX_POPULATE_CHESTS];
    size_t               chest_count;
} wg_populate_report;

const char*   wg_last_error(void); // <- borrowed thread-local string, valid until next error on this thread, do NOT free
wg_generator* wg_create(int64_t seed, wg_dimension dim); // <- allocates immutable generator & precomputes noise permutation tables; free with wg_destroy()
void          wg_destroy(wg_generator* gen); // <- destroys generator handle (safe on NULL)
int64_t       wg_get_seed(const wg_generator* gen); // <- returns world seed, or 0 if NULL
wg_dimension  wg_get_dimension(const wg_generator* gen); // <- returns dimension, or WG_DIM_OVERWORLD if NULL

void    wg_rng_seed(wg_java_rng* rng, int64_t seed); // <- initializes 48-bit LCG state via (seed ^ 0x5DEECE66D) & ((1<<48)-1)
int32_t wg_rng_next_int(wg_java_rng* rng); // <- returns signed 32-bit next(32)
int32_t wg_rng_next_int_bound(wg_java_rng* rng, int32_t bound); // <- exact Java nextInt(bound) with power-of-two fast path; returns 0 if bound <= 0
int64_t wg_rng_next_long(wg_java_rng* rng); // <- exact Java ((int64_t)next(32) << 32) + next(32)
float   wg_rng_next_float(wg_java_rng* rng); // <- exact Java next(24) / (float)(1 << 24)
double  wg_rng_next_double(wg_java_rng* rng); // <- exact Java (((int64_t)next(26) << 27) + next(27)) / (double)(1LL << 53)
double  wg_rng_next_gaussian(wg_java_rng* rng); // <- exact Java Marsaglia polar Gaussian

bool        wg_sample_climate(const wg_generator* gen, int32_t world_x, int32_t world_z, wg_climate_sample* out_sample); // <- evaluates 2D Simplex climate & biome at one world column
bool        wg_generate_biome_map(const wg_generator* gen, int32_t chunk_x, int32_t chunk_z, uint8_t* out_biomes, float* out_temp, float* out_rain); // <- fills 256-entry ZX maps (any output pointer may be NULL)
const char* wg_biome_name(wg_biome biome); // <- returns static ASCII biome name, or "" if invalid
wg_weather  wg_biome_weather(wg_biome biome); // <- returns dry/rain/snow classification for biome

bool wg_generate_chunk(const wg_generator* gen, int32_t chunk_x, int32_t chunk_z, wg_chunk* out_chunk); // <- fills caller-owned chunk with base terrain, biome surface, bedrock, caves, climate, and heightmap
void wg_recompute_heightmap(wg_chunk* chunk); // <- recomputes ZX heightmap[256] from blocks[32768] (safe on NULL)
bool wg_find_spawn(const wg_generator* gen, int32_t* out_x, int32_t* out_y, int32_t* out_z); // <- locates authentic Beta 1.7.3 sand-top spawn point starting near (0, 0)

bool wg_populate_chunk(const wg_generator* gen, int32_t chunk_x, int32_t chunk_z, wg_chunk_window* window, wg_populate_report* out_report); // <- decorates 2x2 chunk window with lakes, dungeons, ores, trees, flora, snow/ice (or Nether glowstone/fire); out_report may be NULL

size_t  wg_block_index(int x, int y, int z); // <- returns XZY index (x * 16 + z) * 128 + y
size_t  wg_height_index(int x, int z); // <- returns ZX index z * 16 + x
uint8_t wg_nibble_get(const uint8_t* nibbles, int x, int y, int z); // <- reads 4-bit nibble at (x,y,z), or 0 if NULL/OOB
void    wg_nibble_set(uint8_t* nibbles, int x, int y, int z, uint8_t value); // <- writes low 4 bits of value at (x,y,z) (safe on NULL/OOB)

#ifdef __cplusplus
}
#endif

#endif // WORLDGEN_H