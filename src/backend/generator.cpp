#include "generator.h"

#include "caves.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace {

CaveColumnInfo to_cave_col(const Generator::ColumnInfo& col) {
    return CaveColumnInfo{col.height, col.biome};
}

FeatureColumnInfo to_feature_col(const Generator::ColumnInfo& col) {
    return FeatureColumnInfo{
        col.height,
        col.biome,
        col.temperature,
        col.erosion,
        col.continentalness
    };
}

} // namespace

Generator::Generator() = default;
Generator::~Generator() = default;

void Generator::init(const Config& cfg, const char* biomes_dir) {
    cfg_ = cfg;
    noise_.init(cfg_);

    BiomeLoadResult loaded = load_biomes_from_dir(biomes_dir);
    biomes_ = std::move(loaded.biomes);
    fallback_biome_ = std::move(loaded.fallback_biome);
    max_feature_reach_xz_ = loaded.max_feature_reach_xz;
}

const Biome& Generator::select_biome(float cont, float eros, float temp) const {
    return select_biome_for_climate(biomes_, fallback_biome_, cont, eros, temp);
}

int Generator::compute_height_from_samples(float cont, float eros, float rel) const {
    const float base = NoiseField::eval_curve(cfg_.curve_continentalidade, cont);
    const float amp  = NoiseField::eval_curve(cfg_.curve_erosao, eros);
    const float h    = base + amp * rel;

    int hi = static_cast<int>(std::lround(h));
    if (hi < 1) hi = 1;
    if (hi > world_const::WORLD_HEIGHT - 2) {
        hi = world_const::WORLD_HEIGHT - 2;
    }
    return hi;
}

int Generator::compute_height(int wx, int wz) const {
    const float cont = noise_.sample_continentalidade(static_cast<float>(wx), static_cast<float>(wz));
    const float eros = noise_.sample_erosao(static_cast<float>(wx), static_cast<float>(wz));
    const float rel  = noise_.sample_relevo(static_cast<float>(wx), static_cast<float>(wz));
    return compute_height_from_samples(cont, eros, rel);
}

int Generator::surface_height_at(int wx, int wz) const {
    return compute_height(wx, wz);
}

Generator::BiomeSample Generator::biome_sample_at(int wx, int wz) const {
    const float cont = noise_.sample_continentalidade(static_cast<float>(wx), static_cast<float>(wz));
    const float eros = noise_.sample_erosao(static_cast<float>(wx), static_cast<float>(wz));
    const float temp = noise_.sample_temperatura(static_cast<float>(wx), static_cast<float>(wz));

    BiomeSample out;
    out.name            = select_biome(cont, eros, temp).name.c_str();
    out.temperature     = temp;
    out.erosion         = eros;
    out.continentalness = cont;
    return out;
}

const char* Generator::biome_name_at(int wx, int wz) const {
    return biome_sample_at(wx, wz).name;
}

Generator::ColumnInfo Generator::column_info_at(int wx, int wz) const {
    const float cont = noise_.sample_continentalidade(static_cast<float>(wx), static_cast<float>(wz));
    const float eros = noise_.sample_erosao(static_cast<float>(wx), static_cast<float>(wz));
    const float temp = noise_.sample_temperatura(static_cast<float>(wx), static_cast<float>(wz));
    const float rel  = noise_.sample_relevo(static_cast<float>(wx), static_cast<float>(wz));

    ColumnInfo info;
    info.height          = compute_height_from_samples(cont, eros, rel);
    info.biome           = &select_biome(cont, eros, temp);
    info.temperature     = NoiseField::clamp_unit(temp);
    info.erosion         = NoiseField::clamp_unit(eros);
    info.continentalness = NoiseField::clamp_unit(cont);
    return info;
}

bool Generator::is_carved_at(int wx, int wy, int wz, const ColumnInfo* col_hint) const {
    if (wy < 1) return false;

    ColumnInfo col_storage;
    const ColumnInfo* col = col_hint;
    if (!col) {
        col_storage = column_info_at(wx, wz);
        col = &col_storage;
    }

    const CaveColumnInfo hint = to_cave_col(*col);
    return is_cave_carved_at(noise_, cfg_, wx, wy, wz, &hint);
}

void Generator::carve_caves(const ChunkPos& cp,
                            const ColumnInfo* local_cols,
                            Chunk& chunk) const {
    constexpr int NUM_COLS = world_const::CHUNK_SIZE * world_const::CHUNK_SIZE;
    std::vector<CaveColumnInfo> cave_cols(NUM_COLS);
    for (int i = 0; i < NUM_COLS; ++i) {
        cave_cols[i] = to_cave_col(local_cols[i]);
    }
    carve_caves_in_chunk(noise_, cfg_, cp, cave_cols.data(), chunk);
}

void Generator::generate_chunk(const ChunkPos& cp, Chunk& chunk) const {
    const int base_x = static_cast<int>(cp.x) * world_const::CHUNK_SIZE;
    const int base_y = static_cast<int>(cp.y) * world_const::CHUNK_SIZE;
    const int base_z = static_cast<int>(cp.z) * world_const::CHUNK_SIZE;

    constexpr int NUM_COLS = world_const::CHUNK_SIZE * world_const::CHUNK_SIZE;
    ColumnInfo local_cols[NUM_COLS];

    for (int lz = 0; lz < world_const::CHUNK_SIZE; ++lz) {
        for (int lx = 0; lx < world_const::CHUNK_SIZE; ++lx) {
            const float wx = static_cast<float>(base_x + lx);
            const float wz = static_cast<float>(base_z + lz);

            const float cont = noise_.sample_continentalidade(wx, wz);
            const float eros = noise_.sample_erosao(wx, wz);
            const float temp = noise_.sample_temperatura(wx, wz);
            const float rel  = noise_.sample_relevo(wx, wz);

            const int h = compute_height_from_samples(cont, eros, rel);
            const Biome& biome = select_biome(cont, eros, temp);
            const bool freeze = biome.freezes_water;
            const BlockID surf = biome.surface_block;
            const BlockID sub  = biome.subsurface_block;
            const int sub_depth = biome.subsurface_depth;

            ColumnInfo& ci = local_cols[lz * world_const::CHUNK_SIZE + lx];
            ci.height          = h;
            ci.biome           = &biome;
            ci.temperature     = NoiseField::clamp_unit(temp);
            ci.erosion         = NoiseField::clamp_unit(eros);
            ci.continentalness = NoiseField::clamp_unit(cont);

            for (int ly = 0; ly < world_const::CHUNK_SIZE; ++ly) {
                const int wy = base_y + ly;
                if (wy > h) {
                    if (wy <= cfg_.sea_level) {
                        BlockID water = block_id_or("agua");
                        if (freeze && wy == cfg_.sea_level) {
                            water = block_id_or("gelo");
                        }
                        chunk.set(lx, ly, lz, water);
                    } else {
                        chunk.set(lx, ly, lz, block_id::AR);
                    }
                } else if (wy == h) {
                    chunk.set(lx, ly, lz, surf);
                } else if (wy >= h - sub_depth) {
                    chunk.set(lx, ly, lz, sub);
                } else {
                    chunk.set(lx, ly, lz, block_id_or("pedra"));
                }
            }
        }
    }

    carve_caves(cp, local_cols, chunk);

    std::vector<FeatureColumnInfo> feat_cols(NUM_COLS);
    for (int i = 0; i < NUM_COLS; ++i) {
        feat_cols[i] = to_feature_col(local_cols[i]);
    }

    FeaturePlacementContext feat_ctx{
        cfg_,
        noise_,
        cp,
        chunk,
        feat_cols.data(),
        max_feature_reach_xz_,
        [this](int wx, int wz) { return to_feature_col(column_info_at(wx, wz)); },
        [this](int wx, int wz) { return surface_height_at(wx, wz); }
    };
    apply_features_to_chunk(feat_ctx);

    chunk.generated = true;
    chunk.needsMesh = true;
}