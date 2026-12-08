// src/backend/mesher.h
#pragma once

#include "chunk.h"
#include "messages.h"
#include "world.h"

#include <cstdint>
#include <vector>

// Mesher: gera os buffers de vertices e indices de um chunk na thread do backend.
//   build_chunk_mesh(): monta os meshes opaco, recortado e translucido.
//   compute_affected_chunks(): retorna os chunks que precisam de remesh apos edicao.

struct MeshData {
    std::vector<Vertex>        opaque_vertices;
    std::vector<std::uint32_t> opaque_indices;
    std::vector<Vertex>        cutout_vertices;
    std::vector<std::uint32_t> cutout_indices;
    std::vector<Vertex>        transparent_vertices;
    std::vector<std::uint32_t> transparent_indices;
    std::vector<PointLight>    lights;

    void clear() {
        opaque_vertices.clear();
        opaque_indices.clear();
        cutout_vertices.clear();
        cutout_indices.clear();
        transparent_vertices.clear();
        transparent_indices.clear();
        lights.clear();
    }

    bool empty() const {
        return opaque_indices.empty() && cutout_indices.empty() && transparent_indices.empty();
    }
};

class Mesher {
public:
    Mesher() = default;

    // Monta o mesh do chunk `cp` (vazio se nao existir).
    // Vizinhos ausentes sao tratados como face invisivel ate carregarem.
    MeshData build_chunk_mesh(const World& world, const ChunkPos& cp) const;

    // Dado um bloco alterado em (wx, wy, wz), preenche `out` com os chunks
    // cujo mesh precisa ser refeito. Nao marca needsMesh — quem chama decide.
    //
    // Regras:
    //  - o chunk do bloco sempre entra;
    //  - se o bloco esta na borda do chunk (indice local 0 ou 31 em qualquer
    //    eixo), os chunks vizinhos daquela face entram;
    void compute_affected_chunks(const World& world,
                                 int wx, int wy, int wz,
                                 std::vector<ChunkPos>& out) const;

private:
    // Consulta o bloco vizinho a uma face, atravessando chunks via cache dos
    // 6 vizinhos. Devolve AR se o chunk vizinho nao estiver carregado.
    BlockID neighbor_block(const Chunk& self,
                           const Chunk* const neighbors[6],
                           int lx, int ly, int lz,
                           int face) const;
};