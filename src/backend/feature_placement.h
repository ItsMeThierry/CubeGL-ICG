#pragma once

#include "biome_features.h"
#include "biome_loader.h"
#include "chunk.h"
#include "config.h"

#include <functional>

class NoiseField;

struct FeatureColumnInfo {
    int          height          = 1;
    const Biome* biome           = nullptr;
    float        temperature     = 0.0f;
    float        erosion         = 0.0f;
    float        continentalness = 0.0f;
};

struct FeaturePlacementContext {
    const Config&      cfg;
    const NoiseField&  noise;
    const ChunkPos&    cp;
    Chunk&             chunk;
    const FeatureColumnInfo* local_cols; // tamanho CHUNK_SIZE * CHUNK_SIZE
    int                max_feature_reach_xz = 0;

    // Consulta coluna fora da regiao XZ local do chunk.
    std::function<FeatureColumnInfo(int wx, int wz)> lookup_column_outside;

    // Consulta altura da superficie em (wx, wz) para checar `free_sides`.
    std::function<int(int wx, int wz)> surface_height_at;
};

// Aplica as features das colunas dentro do chunk e da margem `max_feature_reach_xz`
// sobre `chunk`, respeitando regras de colocacao e evitando origem escavada por caverna.
void apply_features_to_chunk(const FeaturePlacementContext& ctx);