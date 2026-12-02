#include "worldgen.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace {

inline constexpr int64_t kDefaultSeed = -1778832494LL; // "Glacier"

namespace blk {
inline constexpr uint8_t Air = 0, Stone = 1, Grass = 2, Dirt = 3, Cobble = 4, Bedrock = 7;
inline constexpr uint8_t WaterFlow = 8, WaterStill = 9, LavaFlow = 10, LavaStill = 11;
inline constexpr uint8_t Sand = 12, Gravel = 13, GoldOre = 14, IronOre = 15, CoalOre = 16;
inline constexpr uint8_t Log = 17, Leaves = 18, LapisOre = 21, Sandstone = 24, Mossy = 48;
inline constexpr uint8_t Fire = 51, Spawner = 52, Chest = 54, DiamondOre = 56, Redstone = 73;
inline constexpr uint8_t SnowLayer = 78, Ice = 79, Clay = 82;
inline constexpr uint8_t Netherrack = 87, SoulSand = 88, Glowstone = 89;
} // namespace blk

struct Rgb { uint8_t r, g, b; };

struct GenGuard {
    wg_generator* ptr = nullptr;
    GenGuard(int64_t seed, wg_dimension dim) : ptr(wg_create(seed, dim)) {}
    ~GenGuard() { wg_destroy(ptr); }
    GenGuard(const GenGuard&) = delete;
    GenGuard& operator=(const GenGuard&) = delete;
};

std::string resolve_output_dir() {
    std::error_code ec;
    if (!std::filesystem::exists("include/worldgen.h", ec) &&
        std::filesystem::exists("../include/worldgen.h", ec)) {
        return "test_tmp";
    }
    return "build/test_tmp";
}

bool write_bmp_24(const std::string& filename, int w, int h, const std::vector<Rgb>& pixels) {
    if (w <= 0 || h <= 0 || pixels.size() < static_cast<size_t>(w) * static_cast<size_t>(h)) return false;
    std::error_code ec;
    const std::string dir = resolve_output_dir();
    std::filesystem::create_directories(dir, ec);
    if (ec) return false;

    const uint32_t row_stride = static_cast<uint32_t>((w * 3 + 3) & ~3);
    const uint32_t img_bytes  = row_stride * static_cast<uint32_t>(h);
    uint8_t hdr[54]{};
    hdr[0] = 'B'; hdr[1] = 'M';
    auto put32 = [&hdr](int off, uint32_t v) noexcept {
        hdr[off + 0] = static_cast<uint8_t>(v & 0xFFu);
        hdr[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
        hdr[off + 2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
        hdr[off + 3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
    };
    put32(2, 54u + img_bytes); put32(10, 54u); put32(14, 40u);
    put32(18, static_cast<uint32_t>(w));
    put32(22, static_cast<uint32_t>(-h)); // Top-down scanlines
    hdr[26] = 1u; hdr[28] = 24u;
    put32(34, img_bytes);

    std::ofstream out(dir + "/" + filename, std::ios::binary);
    if (!out) return false;
    out.write(reinterpret_cast<const char*>(hdr), 54);
    std::vector<uint8_t> row(row_stride, 0u);
    for (int y = 0; y < h; ++y) {
        const size_t row_off = static_cast<size_t>(y) * static_cast<size_t>(w);
        for (int x = 0; x < w; ++x) {
            const Rgb& p = pixels[row_off + static_cast<size_t>(x)];
            row[x * 3 + 0] = p.b; row[x * 3 + 1] = p.g; row[x * 3 + 2] = p.r;
        }
        out.write(reinterpret_cast<const char*>(row.data()), static_cast<std::streamsize>(row_stride));
    }
    return static_cast<bool>(out);
}

bool is_water(uint8_t id) noexcept { return id == blk::WaterFlow || id == blk::WaterStill; }
bool is_lava(uint8_t id) noexcept  { return id == blk::LavaFlow  || id == blk::LavaStill; }
bool is_ore(uint8_t id) noexcept {
    return id == blk::GoldOre || id == blk::IronOre || id == blk::CoalOre ||
           id == blk::LapisOre || id == blk::DiamondOre || id == blk::Redstone;
}

Rgb shade_surface_pixel(uint8_t biome, uint8_t top_blk, uint8_t surface_y,
                        uint8_t bed_y, int slope_dx, int slope_dz) noexcept {
    if (is_water(top_blk) || top_blk == blk::Ice) {
        const int depth = std::clamp(63 - static_cast<int>(bed_y), 0, 32);
        const int r = (top_blk == blk::Ice) ? 168 : std::max(14, 52 - depth);
        const int g = (top_blk == blk::Ice) ? 206 : std::max(58, 128 - depth * 2);
        const int b = (top_blk == blk::Ice) ? 242 : std::max(148, 224 - depth * 2);
        return {static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b)};
    }
    if (is_lava(top_blk)) return {238, 86, 20};

    static constexpr std::array<Rgb, WG_BIOME_COUNT> kPalette = {{
        {36, 152, 38}, {76, 112, 64}, {98, 158, 56}, {54, 134, 48}, {178, 170, 74}, {136, 158, 88},
        {68, 122, 98}, {232, 212, 136}, {148, 190, 86}, {208, 228, 236}, {228, 240, 246}, {142, 44, 36}
    }};
    Rgb base = (biome < WG_BIOME_COUNT) ? kPalette[biome] : Rgb{128, 128, 128};
    if (top_blk == blk::Sand) base = {230, 214, 146};
    else if (top_blk == blk::Gravel) base = {144, 138, 136};
    else if (top_blk == blk::Stone) base = {126, 126, 130};

    // Northwest directional hillshading + elevation brightness
    const double elev_f = 0.78 + 0.34 * (std::clamp<int>(surface_y, 56, 120) - 56) / 64.0;
    const double hill_f = std::clamp(1.0 + (slope_dx + slope_dz) * 0.045, 0.62, 1.38);
    const double f = elev_f * hill_f;
    auto sc = [f](uint8_t c) noexcept {
        return static_cast<uint8_t>(std::clamp(static_cast<int>(static_cast<double>(c) * f), 0, 255));
    };
    return {sc(base.r), sc(base.g), sc(base.b)};
}

Rgb slice_block_rgb(uint8_t id, int y) noexcept {
    if (id == blk::Air) {
        return {static_cast<uint8_t>(118 + (y * 38) / 128),
                static_cast<uint8_t>(174 + (y * 42) / 128),
                static_cast<uint8_t>(196 + (y * 56) / 128)};
    }
    if (id == blk::Bedrock) return {26, 26, 30};
    if (id == blk::Stone) return {124, 124, 128};
    if (is_ore(id)) return {228, 196, 62};
    if (is_water(id)) return {36, 98, 214};
    if (is_lava(id)) return {236, 90, 22};
    if (id == blk::Grass) return {74, 168, 54};
    if (id == blk::Dirt) return {134, 96, 67};
    if (id == blk::Sand || id == blk::Sandstone) return {222, 208, 150};
    if (id == blk::Gravel) return {144, 138, 136};
    if (id == blk::SnowLayer || id == blk::Ice) return {234, 246, 252};
    return {150, 150, 150};
}

// Generates a 1:1 block-per-pixel terrain + ocean + hillshaded biome atlas
bool render_terrain_atlas_bmp(const wg_generator* gen, int32_t center_cx, int32_t center_cz,
                              int chunks_w, int chunks_h, const std::string& filename,
                              bool mark_farlands_line) {
    const int W = chunks_w * 16;
    const int H = chunks_h * 16;
    const size_t total = static_cast<size_t>(W) * static_cast<size_t>(H);
    std::vector<uint8_t> biome_grid(total, 0), top_grid(total, 0), surf_y(total, 0), bed_y(total, 0);

    const int32_t start_cx = center_cx - chunks_w / 2;
    const int32_t start_cz = center_cz - chunks_h / 2;
    const unsigned hw = std::max(1u, std::min(8u, std::thread::hardware_concurrency()));
    std::vector<std::thread> workers;

    for (unsigned tid = 0; tid < hw; ++tid) {
        workers.emplace_back([&, tid]() {
            auto chunk = std::make_unique<wg_chunk>();
            const int cz0 = (static_cast<int>(tid) * chunks_h) / static_cast<int>(hw);
            const int cz1 = (static_cast<int>(tid + 1u) * chunks_h) / static_cast<int>(hw);
            for (int dz = cz0; dz < cz1; ++dz) {
                for (int dx = 0; dx < chunks_w; ++dx) {
                    if (!wg_generate_chunk(gen, start_cx + dx, start_cz + dz, chunk.get())) continue;
                    for (int lz = 0; lz < 16; ++lz) {
                        for (int lx = 0; lx < 16; ++lx) {
                            const size_t hidx = wg_height_index(lx, lz);
                            const uint8_t h = chunk->heightmap[hidx];
                            const int ty = (h > 0) ? (static_cast<int>(h) - 1) : 0;
                            const uint8_t tblk = chunk->blocks[wg_block_index(lx, ty, lz)];
                            uint8_t by = static_cast<uint8_t>(ty);
                            if (is_water(tblk) || tblk == blk::Ice) {
                                for (int y = ty; y >= 0; --y) {
                                    const uint8_t b = chunk->blocks[wg_block_index(lx, y, lz)];
                                    if (!is_water(b) && b != blk::Ice) { by = static_cast<uint8_t>(y); break; }
                                }
                            }
                            const size_t pidx = static_cast<size_t>(dz * 16 + lz) * static_cast<size_t>(W) +
                                                static_cast<size_t>(dx * 16 + lx);
                            biome_grid[pidx] = chunk->biome_ids[hidx];
                            top_grid[pidx]   = tblk;
                            surf_y[pidx]     = h;
                            bed_y[pidx]      = by;
                        }
                    }
                }
            }
        });
    }
    for (auto& w : workers) w.join();

    std::vector<Rgb> pixels(total);
    for (int py = 0; py < H; ++py) {
        const int32_t wz = (start_cz * 16) + py;
        for (int px = 0; px < W; ++px) {
            const int32_t wx = (start_cx * 16) + px;
            const size_t idx = static_cast<size_t>(py) * static_cast<size_t>(W) + static_cast<size_t>(px);
            const int sdx = (px > 0) ? (static_cast<int>(surf_y[idx]) - static_cast<int>(surf_y[idx - 1])) : 0;
            const int sdz = (py > 0) ? (static_cast<int>(surf_y[idx]) - static_cast<int>(surf_y[idx - W])) : 0;
            Rgb col = shade_surface_pixel(biome_grid[idx], top_grid[idx], surf_y[idx], bed_y[idx], sdx, sdz);

            if (mark_farlands_line && (std::abs(wx) == WG_FAR_LANDS_START || std::abs(wz) == WG_FAR_LANDS_START)) {
                col = {255, 48, 48}; // Exact Far Lands +/- 12,550,821 border line
            } else if ((px == W / 2 || py == H / 2) && ((px + py) % 4 == 0)) {
                col = {240, 70, 70}; // Dashed center crosshair
            }
            pixels[idx] = col;
        }
    }
    return write_bmp_24(filename, W, H, pixels);
}

void draw_slice_panel(std::vector<Rgb>& img, int img_w, int panel_x, int panel_y,
                      const wg_chunk& left, const wg_chunk& right, int z,
                      bool slice_along_x, int highlight_local_x) {
    constexpr int kScaleX = 16; // 32 columns * 16 = 512 px
    constexpr int kScaleY = 2;  // 128 levels * 2  = 256 px
    for (int y = 0; y < 128; ++y) {
        const int py0 = panel_y + (127 - y) * kScaleY;
        for (int g = 0; g < 32; ++g) {
            const wg_chunk& c = (g < 16) ? left : right;
            const int l = g & 15;
            const uint8_t id = slice_along_x ? c.blocks[wg_block_index(l, y, z)]
                                             : c.blocks[wg_block_index(z, y, l)];
            Rgb col = slice_block_rgb(id, y);
            if (y == 63 && id == blk::Air) {
                col = {100, 155, 225}; // Subtle sea-level horizon guide
            }
            if (highlight_local_x >= 0 && g == highlight_local_x && (y % 4 != 0)) {
                col = {255, 52, 52};   // Exact X = +/- 12,550,821 transition line
            }
            for (int sy = 0; sy < kScaleY; ++sy) {
                for (int sx = 0; sx < kScaleX; ++sx) {
                    const size_t idx = static_cast<size_t>(py0 + sy) * static_cast<size_t>(img_w) +
                                       static_cast<size_t>(panel_x + g * kScaleX + sx);
                    img[idx] = col;
                }
            }
        }
    }
}

bool run_world_atlas(int64_t seed, int32_t cx, int32_t cz) {
    GenGuard gen(seed, WG_DIM_OVERWORLD);
    if (!gen.ptr) return false;
    const auto t0 = std::chrono::steady_clock::now();
    if (!render_terrain_atlas_bmp(gen.ptr, cx, cz, 64, 64, "world_atlas.bmp", false)) return false;
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - t0).count();

    int32_t sx = 0, sy = 0, sz = 0;
    wg_find_spawn(gen.ptr, &sx, &sy, &sz);
    std::cout << "\n=== [1] High-Res 1:1 Terrain, Ocean & Biome Atlas ===\n"
              << "Seed: " << seed << " | Center Chunk: (" << cx << "," << cz << ") | Spawn: ("
              << sx << "," << sy << "," << sz << ")\n"
              << "Rendered 1024x1024 blocks (4,096 chunks, 134,217,728 voxels) in " << ms << " ms\n"
              << "Exported: build/test_tmp/world_atlas.bmp (1:1 block resolution for Zoom In/Out)\n";
    return true;
}

bool run_farlands_complete(int64_t seed) {
    GenGuard gen(seed, WG_DIM_OVERWORLD);
    if (!gen.ptr) return false;

    // Positive +X border: chunk 784426 covers [12,550,816 .. 12,550,831], crossing 12,550,821 at local x=5
    constexpr int32_t kPosCx = 784426;
    // Negative -X border: chunk -784428 covers [-12,550,848 .. -12,550,833], -784427 covers [-12,550,832 .. -12,550,817]
    constexpr int32_t kNegCx = -784428;

    auto pos_l = std::make_unique<wg_chunk>(), pos_r = std::make_unique<wg_chunk>();
    auto neg_l = std::make_unique<wg_chunk>(), neg_r = std::make_unique<wg_chunk>();
    auto deep_l = std::make_unique<wg_chunk>(), deep_r = std::make_unique<wg_chunk>();
    auto cor_l = std::make_unique<wg_chunk>(), cor_r = std::make_unique<wg_chunk>();

    if (!wg_generate_chunk(gen.ptr, kPosCx, 0, pos_l.get()) ||
        !wg_generate_chunk(gen.ptr, kPosCx + 1, 0, pos_r.get()) ||
        !wg_generate_chunk(gen.ptr, kNegCx, 0, neg_l.get()) ||
        !wg_generate_chunk(gen.ptr, kNegCx + 1, 0, neg_r.get()) ||
        !wg_generate_chunk(gen.ptr, kPosCx + 12, 0, deep_l.get()) ||
        !wg_generate_chunk(gen.ptr, kPosCx + 13, 0, deep_r.get()) ||
        !wg_generate_chunk(gen.ptr, kPosCx, kPosCx, cor_l.get()) ||
        !wg_generate_chunk(gen.ptr, kPosCx + 1, kPosCx, cor_r.get())) {
        return false;
    }

    // 1. Export 4-panel 1024x512 Panorama BMP (+X, -X, Deep +X, Corner +X/+Z)
    constexpr int kPanW = 1024, kPanH = 512;
    std::vector<Rgb> pan(kPanW * kPanH, {20, 22, 26});
    draw_slice_panel(pan, kPanW, 0,   0,   *pos_l,  *pos_r,  8, true,  5);  // +12,550,821
    draw_slice_panel(pan, kPanW, 512, 0,   *neg_l,  *neg_r,  8, true,  27); // -12,550,821
    draw_slice_panel(pan, kPanW, 0,   256, *deep_l, *deep_r, 8, true,  -1); // Deep +X Swiss-cheese layers
    draw_slice_panel(pan, kPanW, 512, 256, *cor_l,  *cor_r,  8, true,  5);  // Corner (+12,550,821, +12,550,821)
    if (!write_bmp_24("farlands_panorama.bmp", kPanW, kPanH, pan)) return false;

    // 2. Export 1024x512 Top-Down 1:1 map straddling X = +12,550,821
    if (!render_terrain_atlas_bmp(gen.ptr, kPosCx, 0, 64, 32, "farlands_topdown.bmp", true)) return false;

    // 3. Export exact Y & Air column telemetry CSV + concise terminal table
    std::ofstream csv(resolve_output_dir() + "/farlands_y_profile.csv");
    csv << "world_x,zone,top_y,water_blocks,air_blocks,solid_blocks\n";

    std::cout << "\n=== [2] Far Lands Complete Audit (+/- 12,550,821, Y-Profile & Air Layers) ===\n"
              << "Seed: " << seed << " | WG_FAR_LANDS_START = +/-" << WG_FAR_LANDS_START << "\n"
              << "  World X      | Zone            | Top Y | Water | Air | Solid\n"
              << "  -------------+-----------------+-------+-------+-----+------\n";
    for (int g = 0; g < 32; ++g) {
        const wg_chunk& c = (g < 16) ? *pos_l : *pos_r;
        const int lx = g & 15;
        const int32_t wx = kPosCx * 16 + g;
        int water_cnt = 0, air_cnt = 0, solid_cnt = 0;
        for (int y = 0; y < 128; ++y) {
            const uint8_t b = c.blocks[wg_block_index(lx, y, 8)];
            if (b == blk::Air) ++air_cnt;
            else if (is_water(b)) ++water_cnt;
            else ++solid_cnt;
        }
        const uint8_t top_y = c.heightmap[wg_height_index(lx, 8)];
        const char* zone = (wx < WG_FAR_LANDS_START) ? "Normal Ocean" : "FAR LANDS WALL";
        csv << wx << "," << zone << "," << static_cast<int>(top_y) << ","
            << water_cnt << "," << air_cnt << "," << solid_cnt << "\n";
        if (g >= 2 && g <= 10) {
            std::cout << "  " << std::setw(12) << wx << " | " << std::left << std::setw(15) << zone
                      << std::right << " | " << std::setw(5) << static_cast<int>(top_y)
                      << " | " << std::setw(5) << water_cnt
                      << " | " << std::setw(3) << air_cnt
                      << " | " << std::setw(5) << solid_cnt << "\n";
        }
    }
    std::cout << "Exported:\n"
              << "  1. build/test_tmp/farlands_panorama.bmp (1024x512: +X, -X, Deep +X, Corner)\n"
              << "  2. build/test_tmp/farlands_topdown.bmp  (1024x512: 1:1 aerial view across +12,550,821)\n"
              << "  3. build/test_tmp/farlands_y_profile.csv (column-by-column Y/Air/Water/Solid data)\n";
    return true;
}

bool run_populated_slice(int64_t seed, int32_t cx, int32_t cz, wg_dimension dim) {
    GenGuard gen(seed, dim);
    if (!gen.ptr) return false;
    std::array<std::unique_ptr<wg_chunk>, 4> chunks;
    wg_chunk_window win{};
    wg_populate_report report{};
    static constexpr int32_t dx[4] = {0, 1, 0, 1}, dz[4] = {0, 0, 1, 1};
    for (int i = 0; i < 4; ++i) {
        chunks[static_cast<size_t>(i)] = std::make_unique<wg_chunk>();
        if (!wg_generate_chunk(gen.ptr, cx + dx[i], cz + dz[i], chunks[static_cast<size_t>(i)].get())) return false;
        win.chunks[i] = chunks[static_cast<size_t>(i)].get();
    }
    if (!wg_populate_chunk(gen.ptr, cx, cz, &win, &report)) return false;

    std::vector<Rgb> img(512 * 256);
    draw_slice_panel(img, 512, 0, 0, *chunks[0], *chunks[1], 12, true, -1);
    const std::string fname = (dim == WG_DIM_NETHER) ? "nether_slice.bmp" : "overworld_slice.bmp";
    if (!write_bmp_24(fname, 512, 256, img)) return false;

    std::cout << "\n=== [" << ((dim == WG_DIM_NETHER) ? "4] Nether" : "3] Overworld")
              << " Populated 2x2 Slice (Y=0..127) ===\n"
              << "Seed: " << seed << " | Window: (" << cx << "," << cz << ")..(" << (cx + 1) << "," << (cz + 1) << ")\n"
              << "Dungeons: " << report.spawner_count << " spawner(s), " << report.chest_count << " chest(s)\n"
              << "Exported: build/test_tmp/" << fname << " (512x256)\n";
    return true;
}

int64_t prompt_i64(const char* label, int64_t def_val) {
    std::cout << label << " [" << def_val << "]: ";
    std::string line;
    if (!std::getline(std::cin, line) || line.empty()) return def_val;
    try { return std::stoll(line); } catch (...) { return def_val; }
}

void prompt_chunk_coords(int32_t& cx, int32_t& cz) {
    std::cout << "Center chunk cx cz [" << cx << " " << cz << "]: ";
    std::string line;
    if (!std::getline(std::cin, line) || line.empty()) return;
    std::istringstream iss(line);
    int32_t nx = cx, nz = cz;
    if (iss >> nx >> nz) { cx = nx; cz = nz; }
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--auto") {
            const bool ok = run_world_atlas(kDefaultSeed, 0, 0) &&
                            run_farlands_complete(kDefaultSeed) &&
                            run_populated_slice(kDefaultSeed, 0, 0, WG_DIM_OVERWORLD) &&
                            run_populated_slice(kDefaultSeed, 0, 0, WG_DIM_NETHER);
            return ok ? 0 : 1;
        }
    }

    int64_t seed = kDefaultSeed;
    int32_t cx = 0, cz = 0;
    for (;;) {
        std::cout << "\n=== MC Beta 1.7.3 WorldGen Visual Inspector ===\n"
                  << "[1] 1:1 High-Res Terrain, Ocean & Biome Atlas (world_atlas.bmp 1024x1024)\n"
                  << "[2] Far Lands Complete Suite (+/- 12,550,821 Panorama, Top-Down & CSV)\n"
                  << "[3] Populated 2x2 Overworld Cross-Section (overworld_slice.bmp)\n"
                  << "[4] Populated 2x2 Nether Cross-Section (nether_slice.bmp)\n"
                  << "[0] Exit\nSelect option: ";
        std::string choice;
        if (!std::getline(std::cin, choice) || choice == "0" || choice == "q" || choice == "Q") break;
        if (choice == "1" || choice == "2" || choice == "3" || choice == "4") {
            seed = prompt_i64("World seed", seed);
            if (choice != "2") prompt_chunk_coords(cx, cz);
            if (choice == "1")      run_world_atlas(seed, cx, cz);
            else if (choice == "2") run_farlands_complete(seed);
            else if (choice == "3") run_populated_slice(seed, cx, cz, WG_DIM_OVERWORLD);
            else                    run_populated_slice(seed, cx, cz, WG_DIM_NETHER);
        } else {
            std::cout << "Unknown option.\n";
        }
    }
    return 0;
}