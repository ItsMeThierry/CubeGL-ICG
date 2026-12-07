#pragma once

#include "biome_features.h"
#include "chunk.h" // ou o header que define BlockID e block_id_or

#include <string>
#include <vector>

// Faixa [min, max] de um parametro climatico/geografico de bioma.
struct BiomeRange {
    float min = -1.0e9f;
    float max =  1.0e9f;

    bool contains(float v) const { return v >= min && v <= max; }
};

// Definicao de um bioma carregado de biomas/*.json (RF-04).
struct Biome {
    std::string name             = "planicie";
    int         priority         = 0;
    BiomeRange  temperature      = {};
    BiomeRange  erosion          = {};
    BiomeRange  continentalness  = {};
    BlockID     surface_block    = block_id_or("grama");
    BlockID     subsurface_block = block_id_or("terra");
    int         subsurface_depth = 4;
    bool        freezes_water    = false;
    std::vector<std::string> feature_dirs;
    std::vector<Feature>     features;
};

struct BiomeLoadResult {
    std::vector<Biome> biomes;
    Biome              fallback_biome{};
    int                max_feature_reach_xz = 0;
};

// Carrega os biomas de `biomes_dir`, ordena por prioridade decrescente
// e calcula o maior alcance horizontal (`max_feature_reach_xz`) das features.
BiomeLoadResult load_biomes_from_dir(const char* biomes_dir);

// Seleciona o bioma de maior prioridade que casa com (cont, eros, temp),
// ou `fallback` caso nenhum corresponda. Valores sao clampados para [-1, 1].
const Biome& select_biome_for_climate(const std::vector<Biome>& biomes,
                                      const Biome& fallback,
                                      float cont,
                                      float eros,
                                      float temp);