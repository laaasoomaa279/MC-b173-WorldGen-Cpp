#ifndef WORLDGEN_INTERNAL_HPP
#define WORLDGEN_INTERNAL_HPP

#include "worldgen.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>

/*
We made this internal header to act as the shared C++20 spine connecting all translation units inside src/ behind the frozen C11 ABI in worldgen.h
Everything here stays strictly private to the library — immutable noise & generator layouts (wg_generator), thread-local error reporting...
No <windows.h>, no disk I/O headers, no mutable global state, and no giant lookup tables belong here... 

We hope this spine keeps every module in src/ aligned with b173... Thank you
*/

namespace wg_internal {

namespace id {

inline constexpr uint8_t kAir              = 0;
inline constexpr uint8_t kStone            = 1;
inline constexpr uint8_t kGrass            = 2;
inline constexpr uint8_t kDirt             = 3;
inline constexpr uint8_t kCobblestone      = 4;
inline constexpr uint8_t kBedrock          = 7;
inline constexpr uint8_t kWaterFlowing     = 8;
inline constexpr uint8_t kWaterStill       = 9;
inline constexpr uint8_t kLavaFlowing      = 10;
inline constexpr uint8_t kLavaStill        = 11;
inline constexpr uint8_t kSand             = 12;
inline constexpr uint8_t kGravel           = 13;
inline constexpr uint8_t kGoldOre          = 14;
inline constexpr uint8_t kIronOre          = 15;
inline constexpr uint8_t kCoalOre          = 16;
inline constexpr uint8_t kLog              = 17;
inline constexpr uint8_t kLeaves           = 18;
inline constexpr uint8_t kLapisOre         = 21;
inline constexpr uint8_t kSandstone        = 24;
inline constexpr uint8_t kTallGrass        = 31;
inline constexpr uint8_t kDeadBush         = 32;
inline constexpr uint8_t kDandelion        = 37;
inline constexpr uint8_t kRose             = 38;
inline constexpr uint8_t kBrownMushroom    = 39;
inline constexpr uint8_t kRedMushroom      = 40;
inline constexpr uint8_t kMossyCobblestone = 48;
inline constexpr uint8_t kFire             = 51;
inline constexpr uint8_t kMobSpawner       = 52;
inline constexpr uint8_t kChest            = 54;
inline constexpr uint8_t kDiamondOre       = 56;
inline constexpr uint8_t kRedstoneOre      = 73;
inline constexpr uint8_t kSnowLayer        = 78;
inline constexpr uint8_t kIce              = 79;
inline constexpr uint8_t kCactus           = 81;
inline constexpr uint8_t kClay             = 82;
inline constexpr uint8_t kSugarCane        = 83;
inline constexpr uint8_t kPumpkin          = 86;
inline constexpr uint8_t kNetherrack       = 87;
inline constexpr uint8_t kSoulSand         = 88;
inline constexpr uint8_t kGlowstone        = 89;

inline constexpr uint16_t kItemIronIngot   = 265;
inline constexpr uint16_t kItemString      = 287;
inline constexpr uint16_t kItemGunpowder   = 289;
inline constexpr uint16_t kItemWheat       = 296;
inline constexpr uint16_t kItemBread       = 297;
inline constexpr uint16_t kItemGoldenApple = 322;
inline constexpr uint16_t kItemBucket      = 325;
inline constexpr uint16_t kItemSaddle      = 329;
inline constexpr uint16_t kItemRedstone    = 331;
inline constexpr uint16_t kItemDye         = 351; // meta 3 = cocoa beans
inline constexpr uint16_t kItemRecord13    = 2256;
inline constexpr uint16_t kItemRecordCat   = 2257;

}

inline constexpr bool is_liquid(uint8_t blk) noexcept { // <- checks if the block is flowing/still water or lava so caves and lakes don't carve through liquids weirdly
    return blk == id::kWaterFlowing || blk == id::kWaterStill ||
           blk == id::kLavaFlowing  || blk == id::kLavaStill;
}

inline constexpr bool is_water(uint8_t blk) noexcept { // <- quick check specifically for water blocks (needed when placing clay, sugar cane, or freezing ice)
    return blk == id::kWaterFlowing || blk == id::kWaterStill;
}

inline constexpr bool is_air_or_leaves(uint8_t blk) noexcept { // <- tells tree generators which blocks their branches and canopies are allowed to grow through
    return blk == id::kAir || blk == id::kLeaves;
}

inline constexpr bool is_grass_or_dirt(uint8_t blk) noexcept { // <- checks if the ground underneath is valid soil for planting trees, flowers, or tall grass
    return blk == id::kGrass || blk == id::kDirt;
}

inline constexpr bool is_solid_opaque(uint8_t blk) noexcept { // <- filters out air, fluids, foliage, and non-solid props so dungeons and lakes only anchor into real solid walls
    return blk != id::kAir && !is_liquid(blk) && blk != id::kLeaves &&
           blk != id::kTallGrass && blk != id::kDeadBush &&
           blk != id::kDandelion && blk != id::kRose &&
           blk != id::kBrownMushroom && blk != id::kRedMushroom &&
           blk != id::kFire && blk != id::kSnowLayer &&
           blk != id::kIce && blk != id::kCactus && blk != id::kSugarCane;
}

#if defined(__GNUC__) || defined(__clang__)
__attribute__((format(printf, 1, 2)))
#endif
void        set_error(const char* fmt, ...); // <- writes a formatted error string into the current thread's local error buffer
void        clear_error();                   // <- wipes the thread-local error string once an API call succeeds
const char* get_error();                     // <- grabs the current thread's last error message safely

inline int32_t java_double_to_int32(double d) noexcept { // <- safely saturates huge doubles to int32 limits just like the JVM does (prevents C++ UB and keeps Far Lands intact)
    if (d != d) return 0;
    if (d >= 2147483647.0) return std::numeric_limits<int32_t>::max();
    if (d <= -2147483648.0) return std::numeric_limits<int32_t>::min();
    return static_cast<int32_t>(d);
}

inline int32_t java_floor_double(double d) noexcept { // <- exact replica of Notch's MathHelper.floor_double using our safe int32 saturation
    const int32_t i = java_double_to_int32(d);
    if (i == std::numeric_limits<int32_t>::min()) return i;
    return (d < static_cast<double>(i)) ? (i - 1) : i;
}

inline int32_t java_floor_float(float f) noexcept { // <- float wrapper around java_floor_double for cave and ore angle math
    return java_floor_double(static_cast<double>(f));
}

inline double clamp01(double v) noexcept { // <- locks any double value strictly inside the [0.0, 1.0] range
    return (v < 0.0) ? 0.0 : ((v > 1.0) ? 1.0 : v);
}

inline float clamp01f(float v) noexcept { // <- locks any float value strictly inside [0.0f, 1.0f] (used a lot for temperature and rainfall)
    return (v < 0.0f) ? 0.0f : ((v > 1.0f) ? 1.0f : v);
}

float notch_sin(float rad) noexcept; // <- looks up sine from the 65536-entry lookup table so angles match the original game
float notch_cos(float rad) noexcept; // <- looks up cosine from the same 65536-entry lookup table


inline constexpr size_t block_idx(int x, int y, int z) noexcept { // <- converts local (x, y, z) coordinates into the flat XZY array index
    return static_cast<size_t>((x * WG_CHUNK_DEPTH + z) * WG_CHUNK_HEIGHT + y);
}

inline constexpr size_t height_idx(int x, int z) noexcept { // <- converts local (x, z) coordinates into the flat ZX heightmap/biome index
    return static_cast<size_t>(z * WG_CHUNK_WIDTH + x);
}

inline uint8_t nibble_get_fast(const uint8_t* nibbles, size_t bidx) noexcept { // <- reads a 4-bit metadata value from the packed nibble array without bounds overhead
    const uint8_t byte = nibbles[bidx >> 1];
    return static_cast<uint8_t>((bidx & 1u) ? ((byte >> 4) & 0x0Fu) : (byte & 0x0Fu));
}

inline void nibble_set_fast(uint8_t* nibbles, size_t bidx, uint8_t val) noexcept { // <- writes a 4-bit metadata value into the lower or upper half of a byte based on parity
    uint8_t& byte = nibbles[bidx >> 1];
    const uint8_t m = static_cast<uint8_t>(val & 0x0Fu);
    byte = (bidx & 1u) ? static_cast<uint8_t>((byte & 0x0Fu) | (m << 4))
                       : static_cast<uint8_t>((byte & 0xF0u) | m);
}


struct PerlinOctave {
    uint8_t perm[512]{};
    double  x_coord = 0.0;
    double  y_coord = 0.0;
    double  z_coord = 0.0;
};

struct OctavePerlin {
    static constexpr int kMaxOctaves = 16;
    std::array<PerlinOctave, kMaxOctaves> octaves{};
    int count = 0;
};

struct SimplexOctave {
    uint8_t perm[512]{};
    double  x_coord = 0.0;
    double  y_coord = 0.0;
    double  z_coord = 0.0;
};

struct OctaveSimplex {
    static constexpr int kMaxOctaves = 4;
    std::array<SimplexOctave, kMaxOctaves> octaves{};
    int count = 0;
};


struct ChunkWindowView {
    wg_chunk*           chunks[4]{};
    int32_t             base_x = 0;
    int32_t             base_z = 0;
    wg_populate_report* report = nullptr;

    bool in_bounds(int32_t wx, int32_t wy, int32_t wz) const noexcept { // <- checks if a world-space coordinate falls inside this 32x128x32 2x2 chunk window
        return wy >= 0 && wy < WG_CHUNK_HEIGHT &&
               wx >= base_x && wx < base_x + 32 &&
               wz >= base_z && wz < base_z + 32;
    }

    wg_chunk* resolve(int32_t wx, int32_t wz, int& lx, int& lz) const noexcept { // <- maps world (x, z) to one of the 4 chunks in the window and outputs local [0..15] coords
        const int rx = static_cast<int>(wx - base_x);
        const int rz = static_cast<int>(wz - base_z);
        if (rx < 0 || rx >= 32 || rz < 0 || rz >= 32) return nullptr;
        lx = rx & 15;
        lz = rz & 15;
        return chunks[((rz >= 16) ? 2 : 0) + ((rx >= 16) ? 1 : 0)];
    }

    uint8_t get_block(int32_t wx, int32_t wy, int32_t wz) const noexcept { // <- safely reads a block ID across the 2x2 chunk boundary (returns air if out of bounds)
        if (wy < 0 || wy >= WG_CHUNK_HEIGHT) return id::kAir;
        int lx = 0, lz = 0;
        const wg_chunk* c = resolve(wx, wz, lx, lz);
        return c ? c->blocks[block_idx(lx, static_cast<int>(wy), lz)] : id::kAir;
    }

    void set_block(int32_t wx, int32_t wy, int32_t wz, uint8_t blk, uint8_t meta = 0) const noexcept { // <- safely writes a block ID and its 4-bit metadata anywhere inside the 2x2 window
        if (wy < 0 || wy >= WG_CHUNK_HEIGHT) return;
        int lx = 0, lz = 0;
        wg_chunk* c = resolve(wx, wz, lx, lz);
        if (!c) return;
        const size_t idx = block_idx(lx, static_cast<int>(wy), lz);
        c->blocks[idx] = blk;
        nibble_set_fast(c->metadata, idx, meta);
    }

    int32_t get_height(int32_t wx, int32_t wz) const noexcept { // <- fetches the precomputed surface height at world (x, z) inside the window
        int lx = 0, lz = 0;
        const wg_chunk* c = resolve(wx, wz, lx, lz);
        return c ? static_cast<int32_t>(c->heightmap[height_idx(lx, lz)]) : 0;
    }

    void record_spawner(int32_t wx, int32_t wy, int32_t wz, wg_spawner_kind kind) const noexcept { // <- logs a generated dungeon monster spawner into the caller's populate report
        if (report && report->spawner_count < WG_MAX_POPULATE_SPAWNERS) {
            report->spawners[report->spawner_count++] = wg_spawner_placement{wx, wy, wz, kind};
        }
    }

    wg_chest_placement* alloc_chest(int32_t wx, int32_t wy, int32_t wz) const noexcept { // <- reserves a chest entry in the populate report so dungeon loot items can be filled into it
        if (!report || report->chest_count >= WG_MAX_POPULATE_CHESTS) return nullptr;
        wg_chest_placement& ch = report->chests[report->chest_count++];
        ch = wg_chest_placement{};
        ch.world_x = wx; ch.world_y = wy; ch.world_z = wz;
        return &ch;
    }
};

} // namespace wg_internal

struct wg_generator {
    int64_t      seed = 0;
    wg_dimension dim  = WG_DIM_OVERWORLD;

    wg_internal::OctaveSimplex temp_noise{};
    wg_internal::OctaveSimplex rain_noise{};
    wg_internal::OctaveSimplex detail_noise{};

    wg_internal::OctavePerlin min_limit_noise{};
    wg_internal::OctavePerlin max_limit_noise{};
    wg_internal::OctavePerlin main_noise{};
    wg_internal::OctavePerlin sand_gravel_noise{};
    wg_internal::OctavePerlin stone_noise{};
    wg_internal::OctavePerlin scale_noise{};
    wg_internal::OctavePerlin depth_noise{};
    wg_internal::OctavePerlin forest_noise{};

    wg_internal::OctavePerlin nether_min_limit{};
    wg_internal::OctavePerlin nether_max_limit{};
    wg_internal::OctavePerlin nether_main{};
    wg_internal::OctavePerlin nether_soul_gravel{};
    wg_internal::OctavePerlin nether_netherrack{};
    wg_internal::OctavePerlin nether_scale{};
    wg_internal::OctavePerlin nether_depth{};

    wg_generator() = default;
    wg_generator(const wg_generator&)            = delete;
    wg_generator& operator=(const wg_generator&) = delete;
};

namespace wg_internal {

void   init_perlin_octave(PerlinOctave& oct, wg_java_rng& rng) noexcept; // <- shuffles the 256-entry permutation table and draws random xyz offsets for one Perlin octave
void   init_octave_perlin(OctavePerlin& gen, wg_java_rng& rng, int num_octaves) noexcept; // <- initializes a multi-octave Perlin noise stack using the provided Java RNG
void   sample_perlin_3d(const OctavePerlin& gen, double* out, double x_off, double y_off, double z_off,
                        int x_size, int y_size, int z_size, double x_scale, double y_scale, double z_scale) noexcept; // <- evaluates a 3D grid of multi-octave Perlin noise (used for terrain density)
void   sample_perlin_2d(const OctavePerlin& gen, double* out, int x_off, int z_off,
                        int x_size, int z_size, double x_scale, double z_scale) noexcept; // <- evaluates a 2D horizontal grid of Perlin noise (used for beaches, surface depth, and height scale)
double sample_perlin_point(const OctavePerlin& gen, double x, double z) noexcept; // <- evaluates 2D Perlin noise at a single continuous point (used for forest tree density)

void     init_octave_simplex(OctaveSimplex& gen, wg_java_rng& rng, int num_octaves) noexcept; // <- initializes a 2D Simplex noise stack for climate generation
wg_biome classify_biome(float temp, float rain) noexcept; // <- maps clamped temperature and rainfall values into one of the 12 classic biomes
void     eval_climate_grid(const wg_generator& gen, int32_t world_x, int32_t world_z,
                           int width, int depth, wg_biome* out_biomes, float* out_temp, float* out_rain) noexcept; // <- computes temperature, rainfall, and biome grids over an arbitrary 2D rectangle

void generate_overworld_base(const wg_generator& gen, int32_t cx, int32_t cz, wg_chunk& chunk) noexcept; // <- carves Overworld 3D terrain density, fills sea water, replaces biome surface layers, and lays bedrock
void generate_nether_base(const wg_generator& gen, int32_t cx, int32_t cz, wg_chunk& chunk) noexcept; // <- carves Nether caverns, fills the y<32 lava sea, adds soul sand/gravel patches, and caps roof/floor bedrock

void carve_overworld_caves(const wg_generator& gen, int32_t cx, int32_t cz, wg_chunk& chunk) noexcept; // <- runs the recursive worm cave and circular chamber carver across neighboring Overworld chunks
void carve_nether_caves(const wg_generator& gen, int32_t cx, int32_t cz, wg_chunk& chunk) noexcept; // <- carves wide, rough Nether tunnels through netherrack

bool gen_lake(const ChunkWindowView& view, wg_java_rng& rng, int32_t x, int32_t y, int32_t z, uint8_t liquid_id) noexcept; // <- carves an organic 16x8x16 pocket and fills the bottom half with water or lava
bool gen_minable(const ChunkWindowView& view, wg_java_rng& rng, int32_t x, int32_t y, int32_t z, uint8_t ore_id, int count) noexcept; // <- generates a winding vein of ore, dirt, or gravel inside stone
bool gen_clay(const ChunkWindowView& view, wg_java_rng& rng, int32_t x, int32_t y, int32_t z, int count) noexcept; // <- replaces underwater sand near water with a deposit of clay blocks
bool gen_tree_standard(const ChunkWindowView& view, wg_java_rng& rng, int32_t x, int32_t y, int32_t z, uint8_t wood_meta) noexcept; // <- grows a classic oak (meta 0) or birch (meta 2) tree if space and soil allow
bool gen_tree_big(const ChunkWindowView& view, wg_java_rng& rng, int32_t x, int32_t y, int32_t z) noexcept; // <- grows a tall multi-branching oak tree with spherical leaf clusters
bool gen_tree_taiga1(const ChunkWindowView& view, wg_java_rng& rng, int32_t x, int32_t y, int32_t z) noexcept; // <- grows a narrow, pointed pine-style spruce tree
bool gen_tree_taiga2(const ChunkWindowView& view, wg_java_rng& rng, int32_t x, int32_t y, int32_t z) noexcept; // <- grows a wider, tiered conical spruce tree
bool gen_nether_glowstone(const ChunkWindowView& view, wg_java_rng& rng, int32_t x, int32_t y, int32_t z) noexcept; // <- hangs a branching stalactite cluster of glowstone beneath netherrack ceilings
bool gen_nether_fire(const ChunkWindowView& view, wg_java_rng& rng, int32_t x, int32_t y, int32_t z) noexcept; // <- scatters patches of eternal fire onto exposed netherrack surfaces

void populate_overworld(const wg_generator& gen, int32_t cx, int32_t cz, const ChunkWindowView& view) noexcept; // <- runs the full Overworld (+8,+8) decoration sequence: lakes, dungeons, ores, trees, flora, and snow/ice
void populate_nether(const wg_generator& gen, int32_t cx, int32_t cz, const ChunkWindowView& view) noexcept; // <- runs the Nether (+8,+8) decoration sequence: hidden lava pockets, fire, glowstone, quartz/glowstone clusters, and mushrooms

} // namespace wg_internal

#endif // WORLDGEN_INTERNAL_HPP