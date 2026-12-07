#pragma once

#include "biome_loader.h"
#include "chunk.h"
#include "config.h"
#include "feature_placement.h"
#include "noise_field.h"

#include <cstdint>
#include <string>
#include <vector>

class Generator {
public:
    Generator();
    ~Generator();

    Generator(const Generator&) = delete;
    Generator& operator=(const Generator&) = delete;

    void init(const Config& cfg, const char* biomes_dir = "biomas");

    void generate_chunk(const ChunkPos& cp, Chunk& chunk) const;

    int surface_height_at(int wx, int wz) const;

    const char* biome_name_at(int wx, int wz) const;

    struct BiomeSample {
        const char* name = "?";
        float temperature     = 0.0f;
        float erosion         = 0.0f;
        float continentalness = 0.0f;
    };
    BiomeSample biome_sample_at(int wx, int wz) const;

    struct ColumnInfo {
        int          height          = 1;
        const Biome* biome           = nullptr;
        float        temperature     = 0.0f;
        float        erosion         = 0.0f;
        float        continentalness = 0.0f;
    };
    ColumnInfo column_info_at(int wx, int wz) const;

private:
    const Biome& select_biome(float cont, float eros, float temp) const;

    int compute_height_from_samples(float cont, float eros, float rel) const;
    int compute_height(int wx, int wz) const;

    bool is_carved_at(int wx, int wy, int wz, const ColumnInfo* col_hint = nullptr) const;
    void carve_caves(const ChunkPos& cp,
                     const ColumnInfo* local_cols,
                     Chunk& chunk) const;

    Config cfg_{};
    NoiseField noise_{};

    std::vector<Biome> biomes_;
    Biome              fallback_biome_{};
    int                max_feature_reach_xz_ = 0;
};