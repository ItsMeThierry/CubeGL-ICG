#pragma once

#include "blocks.h"
#include "chunk.h"

#include <cstdint>
#include <string>
#include <vector>

struct BiomeRange;

enum class FeatureType : std::uint8_t {
    Planta = 0,
    Coluna = 1,
    Arvore = 2
};

enum class FeatureDistMode : std::uint8_t {
    Coluna = 0,
    Grade  = 1
};

enum class FeatureMedium : std::uint8_t {
    Ar   = 0,
    Agua = 1
};

enum class FeatureCrownShape : std::uint8_t {
    Esfera = 0,
    Cone   = 1
};

struct Feature {
    std::string   name;
    std::uint32_t name_hash = 0;
    FeatureType   type      = FeatureType::Planta;
    int           order     = 0;

    // Distribuicao
    FeatureDistMode dist_mode        = FeatureDistMode::Coluna;
    float           dist_probability = 0.0f;
    int             dist_cell        = 1;

    // Colocacao
    std::vector<BlockID> base_blocks;
    FeatureMedium        medium         = FeatureMedium::Ar;
    int                  min_water_above = 1;

    bool  has_height_range = false;
    int   height_min       = 0;
    int   height_max       = 383;

    bool  has_temp_range = false;
    float temp_min       = -1.0f;
    float temp_max       =  1.0f;

    bool  has_eros_range = false;
    float eros_min       = -1.0f;
    float eros_max       =  1.0f;

    bool  has_cont_range = false;
    float cont_min       = -1.0f;
    float cont_max       =  1.0f;

    bool  free_sides = false;

    // Geracao (especifica do tipo)
    BlockID block = block_id::AR; // planta e coluna
    int     col_height_min = 1;
    int     col_height_max = 1;

    // Arvore
    BlockID           trunk_block      = block_id::AR;
    int               trunk_height_min = 4;
    int               trunk_height_max = 6;
    BlockID           crown_block      = block_id::AR;
    FeatureCrownShape crown_shape      = FeatureCrownShape::Esfera;
    float             crown_radius     = 2.5f; // esfera
    int               crown_center_y   = -1;   // esfera
    float             crown_irregularity = 0.0f; // esfera
    int               crown_base_radius  = 3;  // cone
    int               crown_height       = 7;  // cone

    // Alcance pre-calculado para avaliacao com margem entre chunks
    int reach_xz    = 0;
    int reach_y_min = 0; // relativo a origem y0 = h + 1
    int reach_y_max = 0; // relativo a origem y0 = h + 1
};

// Carrega todas as features de uma lista de pastas (ex: ["features/planicie"]).
// Valida campos e nomes de blocos; erros citam arquivo e campo em stderr.
// Retorna true se todas as pastas existem e ao menos nao houve erros fatais de IO.
bool load_features_from_dirs(const std::vector<std::string>& dirs,
                             const std::string& biome_name,
                             std::vector<Feature>& out_features,
                             int& out_max_reach_xz);

// Verifica se a feature deve ser tentada na coluna (wx, wz).
bool feature_should_spawn_at(const Feature& f, std::uint32_t seed, int wx, int wz);

// Aplica uma feature cuja origem esta em (wx, y0, wz), escrevendo apenas os
// voxels que caem dentro do `chunk` cuja base e (base_x, base_y, base_z).
void apply_feature_to_chunk(const Feature& f,
                            std::uint32_t seed,
                            int wx, int y0, int wz,
                            int base_x, int base_y, int base_z,
                            Chunk& chunk);
