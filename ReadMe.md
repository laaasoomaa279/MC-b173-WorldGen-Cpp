# MC-b173-WorldGen-Cpp

We create an independent deterministic world generation engine, with no external library dependencies. Designed for **Overworld** + **Nether** + **Climate / Biomes** + **Caves** + **Structures**. By **C++20**. This layer is exposed via a pure C **ABI** (defined in the file `worldgen.h`)

This repository serves as the foundational terrain and procedural math boundary for a modular reconstruction of **MC b173**

Its purpose is to encapsulate the exact 48-bit Java RNG, multi-octave Perlin and Simplex noise stacks, authentic Far Lands int32 saturation, recursive cave carving, and 2x2 chunk decoration behind a simple, immutable, and lock-free thread-safe C interface, ensuring that the rest of the engine just receives clean raw chunk arrays without caring about the math behind them

## 1. To understand

This Module is an isolated and closed module, it doesn't contain **disk I/O**, **NBT serialization**, **lighting propagation**, **physics**, **fluid ticks**, or **third-party libraries**, that means no FastNoise, no GLM, and no coupling to Registry or Storage

### What is Inside (`src/`)
- **Java RNG & Perlin Noise (`random_noise.cpp`):** Bit-exact 48-bit `java.util.Random` LCG, the 65536-entry Notch sine/cosine lookup table, thread-local error reporting, and 3D/2D Octave Perlin noise with UB-free int32 saturation that naturally reproduces the Far Lands at `>= 12,550,821`.
- **Simplex Climate & Biomes (`simplex_climate.cpp`):** 2D Simplex noise stacks for temperature, rainfall, and detail variation, mapping every world column cleanly into all 12 classic biomes and weather rules.
- **Base Terrain Carving (`terrain_base.cpp`):** Overworld 4x16x4 3D density interpolation, sea filling, biome surface/beach replacement, bedrock laying, Nether cavern generation, heightmap computation, and the classic sand-top spawn finder.
- **Recursive Cave Systems (`caves.cpp`):** Worm-like branching tunnel and circular chamber carvers for both the Overworld and the Nether, seeded deterministically across neighboring chunks.
- **Tree Generators (`features_trees.cpp`):** Standard Oak and Birch trees, tall multi-branching Big Oak trees, and both narrow and conical Taiga Spruce variants.
- **World & Nether Features (`features_world.cpp`):** Organic water/lava lakes, winding ore/dirt/gravel veins, underwater clay deposits, and Nether glowstone stalactites plus eternal fire patches.
- **2x2 Chunk Decoration (`populate.cpp`):** Full `(+8, +8)` decoration pipeline across a 4-chunk window — lakes, dungeons (reporting spawner types and 12-item chest loot without touching NBT), ores, trees, flora, snow/ice freezing, and Nether decoration.
- **C11 Lifecycle & Indexing Spine (`api.cpp`):** Immutable `wg_create` / `wg_destroy` setup, chunk generation and population entry points, and safe XZY/ZX/nibble helpers.

### What is Excluded
- ANYTHING RELATED TO STORAGE/PHYSICS/WORLDSIM/RENDER/.. AND DOESN'T HELP IN WORLDGEN-ONLY FEATURES

## 2. Screenshots & Verification

The suite verifies bit-exact terrain generation, Nether cavern slices, authentic Far Lands int32 saturation, and top-down hillshaded biome atlases rendered directly to uncompressed 24-bit BMPs via `test_inspect`:

| 1:1 High-Res Biome & Ocean Atlas (`world_atlas.bmp`) | Nether Vertical Cavern Slice Y=0..127 (`nether_slice.bmp`) |
| :---: | :---: |
| ![World Atlas](Screenshots/world_atlas.bmp) | ![Nether Slice](Screenshots/nether_slice.bmp) |

| Far Lands Top-Down Boundary $X \ge 12,550,821$ | Far Lands 4-Panel Panorama (+X, -X, Deep, Corner) |
| :---: | :---: |
| ![Far Lands Top-Down](Screenshots/farlands_topdown.bmp) | ![Far Lands Panorama](Screenshots/farlands_panorama.bmp) |

| 1:1 Baked Surface Map with Player Spawn (`world_map.bmp`) |
| :---: |
| ![World Map](Screenshots/world_map.bmp) |


## 3. Module Structure

The codebase contains **10 focused, single-responsibility files** (1 public C header and 9 internal C++20 implementation files):

```text
MC-b173-WorldGen-Cpp/
├── include/
│   └── worldgen.h
├── src/
│   ├── internal.hpp
│   ├── random_noise.cpp
│   ├── simplex_climate.cpp
│   ├── terrain_base.cpp
│   ├── caves.cpp
│   ├── features_trees.cpp
│   ├── features_world.cpp
│   ├── populate.cpp
│   └── api.cpp
├── tests/
│   ├── test_c_abi.c
│   ├── test_noise_climate.cpp
│   ├── test_terrain_gen.cpp
│   └── test_inspect.cpp
├── CMakeLists.txt
└── README.md
```

## 4. Build & Run

Requires CMake 3.21+, MinGW-w64 (GCC 16.1.0+ with C++20 and C11 support).

```powershell
cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure -V
.\build\test_inspect.exe --auto
```