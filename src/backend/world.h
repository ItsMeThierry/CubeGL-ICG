#pragma once

#include "chunk.h"
#include "config.h"

#include <array>
#include <cstdint>
#include <unordered_map>
#include <vector>

// World: armazena os chunks carregados (acesso exclusivo da thread do backend).

class World {
public:
    explicit World(const Config& cfg);

    // Acesso a blocos em coordenada de mundo.
    // Retorna AR se o chunk nao estiver carregado (borda do mundo carregado).
    BlockID get_block(int wx, int wy, int wz) const;

    // Escreve um bloco e marca o chunk como dirty e needsMesh.
    void set_block(int wx, int wy, int wz, BlockID id);

    // Acesso direto ao chunk (pode ser nullptr).
    Chunk*       get_chunk(const ChunkPos& p);
    const Chunk* get_chunk(const ChunkPos& p) const;

    // Garante que o chunk exista (cria vazio se preciso). Usado pela geracao.
    Chunk& ensure_chunk(const ChunkPos& p);

    // Coleta os chunks carregados que estao fora do raio esferico `radius`
    // ao redor de (px, py, pz), sem apagar nenhum chunk de `chunks_`.
    void collect_chunks_outside_radius(float px, float py, float pz,
                                       int radius,
                                       std::vector<ChunkPos>& out_outside) const;

    // Atualiza a regiao carregada (esfera 3D) ao redor do jogador.
    // Carrega do mais proximo ao mais distante; descarrega com histerese
    // (raio + 1) para evitar carregar/descarregar em loop na borda.
    // Preenche `out_newly_loaded` e `out_unloaded` com os chunks que
    // entraram e sairam neste tick.
    void update_loaded_region(float px, float py, float pz,
                              std::vector<ChunkPos>& out_newly_loaded,
                              std::vector<ChunkPos>& out_unloaded);

    // Lista de chunks atualmente carregados.
    const std::unordered_map<ChunkPos, Chunk, ChunkPosHash>& chunks() const {
        return chunks_;
    }

    // Versao nao-const, para o backend marcar needsMesh.
    std::unordered_map<ChunkPos, Chunk, ChunkPosHash>& chunks_mutable() {
        return chunks_;
    }

    // Calcula o heightmap (bloco opaco mais alto + 1) das 32x32 colunas de (cx, cz).
    void compute_column_heightmap(
        std::int16_t cx, std::int16_t cz,
        std::array<std::uint16_t,
                   world_const::CHUNK_SIZE * world_const::CHUNK_SIZE>& out) const;

    // Limites do mundo carregado (em blocos de mundo).
    const Config& config() const { return cfg_; }

private:
    bool in_world_bounds(const ChunkPos& p) const;

    Config cfg_;
    std::unordered_map<ChunkPos, Chunk, ChunkPosHash> chunks_;
};