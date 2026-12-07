#pragma once

#include "biome_loader.h"
#include "chunk.h"
#include "config.h"

class NoiseField;

// Coluna minima necessaria para consultar a margem de superficie das cavernas.
struct CaveColumnInfo {
    int         height     = 1;
    const Biome* biome     = nullptr;
};

// Verifica se (wx, wy, wz) esta dentro de uma caverna grande ou tunel
// (intersecao de dois campos 3D), respeitando `wy >= 1` e a margem de superficie
// em colunas de oceano.
bool is_cave_carved_at(const NoiseField& noise,
                       const Config& cfg,
                       int wx,
                       int wy,
                       int wz,
                       const CaveColumnInfo* col_hint = nullptr);

// Escava cavernas grandes e tuneis no chunk `cp` usando grade 3D interpolada
// com passo `CHUNK_SIZE / 4`, preservando superficies e evitando agua flutuando
// fora de colunas de oceano.
void carve_caves_in_chunk(const NoiseField& noise,
                          const Config& cfg,
                          const ChunkPos& cp,
                          const CaveColumnInfo* local_cols,
                          Chunk& chunk);