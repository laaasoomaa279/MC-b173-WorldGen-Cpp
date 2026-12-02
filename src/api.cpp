#include "internal.hpp"

#include <cstdint>
#include <cstring>
#include <new>

namespace {

bool is_valid_dimension(wg_dimension dim) noexcept {
    return dim == WG_DIM_OVERWORLD || dim == WG_DIM_NETHER;
}

bool in_local_bounds(int x, int y, int z) noexcept {
    return x >= 0 && x < WG_CHUNK_WIDTH &&
           y >= 0 && y < WG_CHUNK_HEIGHT &&
           z >= 0 && z < WG_CHUNK_DEPTH;
}

bool validate_window_chunk(const wg_chunk* ch, int32_t expected_x, int32_t expected_z, int slot) noexcept {
    if (!ch) {
        wg_internal::set_error("wg_populate_chunk: window->chunks[%d] is NULL", slot);
        return false;
    }
    if (ch->chunk_x != expected_x || ch->chunk_z != expected_z) {
        wg_internal::set_error(
            "wg_populate_chunk: window->chunks[%d] coords (%d, %d) do not match expected (%d, %d)",
            slot,
            static_cast<int>(ch->chunk_x),
            static_cast<int>(ch->chunk_z),
            static_cast<int>(expected_x),
            static_cast<int>(expected_z));
        return false;
    }
    return true;
}

void init_climate_stacks(wg_generator& gen, int64_t seed) noexcept {
    const uint64_t useed = static_cast<uint64_t>(seed);

    wg_java_rng trng{};
    wg_rng_seed(&trng, static_cast<int64_t>(useed * 9871ULL));
    wg_internal::init_octave_simplex(gen.temp_noise, trng, 4);

    wg_java_rng rrng{};
    wg_rng_seed(&rrng, static_cast<int64_t>(useed * 39811ULL));
    wg_internal::init_octave_simplex(gen.rain_noise, rrng, 4);

    wg_java_rng drng{};
    wg_rng_seed(&drng, static_cast<int64_t>(useed * 543321ULL));
    wg_internal::init_octave_simplex(gen.detail_noise, drng, 2);
}

void init_overworld_stacks(wg_generator& gen, int64_t seed) noexcept {
    wg_java_rng orng{};
    wg_rng_seed(&orng, seed);

    wg_internal::init_octave_perlin(gen.min_limit_noise, orng, 16);
    wg_internal::init_octave_perlin(gen.max_limit_noise, orng, 16);
    wg_internal::init_octave_perlin(gen.main_noise, orng, 8);
    wg_internal::init_octave_perlin(gen.sand_gravel_noise, orng, 4);
    wg_internal::init_octave_perlin(gen.stone_noise, orng, 4);
    wg_internal::init_octave_perlin(gen.scale_noise, orng, 10);
    wg_internal::init_octave_perlin(gen.depth_noise, orng, 16);
    wg_internal::init_octave_perlin(gen.forest_noise, orng, 8);
}

void init_nether_stacks(wg_generator& gen, int64_t seed) noexcept {
    wg_java_rng nrng{};
    wg_rng_seed(&nrng, seed);

    wg_internal::init_octave_perlin(gen.nether_min_limit, nrng, 16);
    wg_internal::init_octave_perlin(gen.nether_max_limit, nrng, 16);
    wg_internal::init_octave_perlin(gen.nether_main, nrng, 8);
    wg_internal::init_octave_perlin(gen.nether_soul_gravel, nrng, 4);
    wg_internal::init_octave_perlin(gen.nether_netherrack, nrng, 4);
    wg_internal::init_octave_perlin(gen.nether_scale, nrng, 10);
    wg_internal::init_octave_perlin(gen.nether_depth, nrng, 16);
}

} // namespace

extern "C" {

wg_generator* wg_create(int64_t seed, wg_dimension dim) {
    if (!is_valid_dimension(dim)) {
        wg_internal::set_error("wg_create: invalid dimension (%d)", static_cast<int>(dim));
        return nullptr;
    }

    wg_generator* gen = new (std::nothrow) wg_generator();
    if (!gen) {
        wg_internal::set_error("wg_create: failed to allocate wg_generator");
        return nullptr;
    }

    gen->seed = seed;
    gen->dim = dim;

    init_climate_stacks(*gen, seed);
    init_overworld_stacks(*gen, seed);
    init_nether_stacks(*gen, seed);

    wg_internal::clear_error();
    return gen;
}

void wg_destroy(wg_generator* gen) {
    delete gen;
}

int64_t wg_get_seed(const wg_generator* gen) {
    return gen ? gen->seed : 0;
}

wg_dimension wg_get_dimension(const wg_generator* gen) {
    return gen ? gen->dim : WG_DIM_OVERWORLD;
}

bool wg_generate_chunk(const wg_generator* gen, int32_t chunk_x, int32_t chunk_z, wg_chunk* out_chunk) {
    if (!gen) {
        wg_internal::set_error("wg_generate_chunk: gen is NULL");
        return false;
    }
    if (!out_chunk) {
        wg_internal::set_error("wg_generate_chunk: out_chunk is NULL");
        return false;
    }
    if (!is_valid_dimension(gen->dim)) {
        wg_internal::set_error("wg_generate_chunk: generator has invalid dimension (%d)", static_cast<int>(gen->dim));
        return false;
    }

    out_chunk->chunk_x = chunk_x;
    out_chunk->chunk_z = chunk_z;
    std::memset(out_chunk->metadata, 0, sizeof(out_chunk->metadata));

    if (gen->dim == WG_DIM_OVERWORLD) {
        wg_internal::generate_overworld_base(*gen, chunk_x, chunk_z, *out_chunk);
        wg_internal::carve_overworld_caves(*gen, chunk_x, chunk_z, *out_chunk);
    } else {
        wg_internal::generate_nether_base(*gen, chunk_x, chunk_z, *out_chunk);
        wg_internal::carve_nether_caves(*gen, chunk_x, chunk_z, *out_chunk);
    }

    wg_recompute_heightmap(out_chunk);
    wg_internal::clear_error();
    return true;
}

bool wg_populate_chunk(const wg_generator* gen,
                       int32_t chunk_x,
                       int32_t chunk_z,
                       wg_chunk_window* window,
                       wg_populate_report* out_report) {
    if (!gen) {
        wg_internal::set_error("wg_populate_chunk: gen is NULL");
        return false;
    }
    if (!window) {
        wg_internal::set_error("wg_populate_chunk: window is NULL");
        return false;
    }
    if (!is_valid_dimension(gen->dim)) {
        wg_internal::set_error("wg_populate_chunk: generator has invalid dimension (%d)", static_cast<int>(gen->dim));
        return false;
    }

    const int32_t cx1 = static_cast<int32_t>(static_cast<uint32_t>(chunk_x) + 1U);
    const int32_t cz1 = static_cast<int32_t>(static_cast<uint32_t>(chunk_z) + 1U);

    if (!validate_window_chunk(window->chunks[0], chunk_x, chunk_z, 0) ||
        !validate_window_chunk(window->chunks[1], cx1, chunk_z, 1) ||
        !validate_window_chunk(window->chunks[2], chunk_x, cz1, 2) ||
        !validate_window_chunk(window->chunks[3], cx1, cz1, 3)) {
        return false;
    }

    if (out_report) {
        *out_report = wg_populate_report{};
    }

    const wg_internal::ChunkWindowView view{
        {window->chunks[0], window->chunks[1], window->chunks[2], window->chunks[3]},
        static_cast<int32_t>(static_cast<uint32_t>(chunk_x) * 16U),
        static_cast<int32_t>(static_cast<uint32_t>(chunk_z) * 16U),
        out_report
    };

    if (gen->dim == WG_DIM_OVERWORLD) {
        wg_internal::populate_overworld(*gen, chunk_x, chunk_z, view);
    } else {
        wg_internal::populate_nether(*gen, chunk_x, chunk_z, view);
    }

    wg_internal::clear_error();
    return true;
}

size_t wg_block_index(int x, int y, int z) {
    return wg_internal::block_idx(x, y, z);
}

size_t wg_height_index(int x, int z) {
    return wg_internal::height_idx(x, z);
}

uint8_t wg_nibble_get(const uint8_t* nibbles, int x, int y, int z) {
    if (!nibbles || !in_local_bounds(x, y, z)) {
        return 0;
    }
    return wg_internal::nibble_get_fast(nibbles, wg_internal::block_idx(x, y, z));
}

void wg_nibble_set(uint8_t* nibbles, int x, int y, int z, uint8_t value) {
    if (!nibbles || !in_local_bounds(x, y, z)) {
        return;
    }
    wg_internal::nibble_set_fast(nibbles, wg_internal::block_idx(x, y, z), value);
}

} // extern "C"
