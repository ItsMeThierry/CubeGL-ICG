#include "mesher.h"

#include "types.h"

#include <array>
#include <cstdint>

// ---------------------------------------------------------------------------
// Tabela de faces.
//
// Cada face tem 4 cantos (0..3). Para cada canto, a posicao (cx,cy,cz) no
// cubo unitario (0 ou 1) e o UV (u,v) na textura.
//
// O UV foi escolhido por face para a textura ficar "em pe" vista de fora.
// A ORDEM dos cantos 0..3 NAO e uniforme entre as faces (algumas estao CW,
// outras CCW vista de fora). Por isso emit_face calcula o winding face a
// face, comparando o produto vetorial dos cantos com a normal da face.
//
// Convencao de UV:
//   topo (+Y):  U=+X, V=+Z
//   base (-Y):  U=+X, V=-Z
//   leste(+X):  U=-Z, V=-Y
//   oeste(-X):  U=+Z, V=-Y
//   sul  (+Z):  U=-X, V=-Y
//   norte(-Z):  U=+X, V=-Y
// ---------------------------------------------------------------------------

namespace {

struct FaceDir {
    int dx, dy, dz;
};

constexpr FaceDir FACE_DIRS[6] = {
    {  0, +1,  0 }, // 0: TOPO (+Y)
    {  0, -1,  0 }, // 1: BASE (-Y)
    { +1,  0,  0 }, // 2: LESTE (+X)
    { -1,  0,  0 }, // 3: OESTE (-X)
    {  0,  0, +1 }, // 4: SUL (+Z)
    {  0,  0, -1 }, // 5: NORTE (-Z)
};

enum class TexSlot : std::uint8_t {
    Topo,
    Base,
    Leste,
    Oeste,
    Sul,
    Norte,
    Unica
};

struct QuadDef {
    int     cx[4], cy[4], cz[4]; // cantos locais (0 ou 1)
    int     cu[4], cv[4];        // UV (0 ou 1)
    TexSlot tex_slot;
    int     light_dir;           // 0..5 = faces, 6 = CRUZ
    int     cull_dir;            // 0..5 = face vizinha, -1 = sem culling
    bool    double_sided;
};

// Modelo CUBO: 6 quads de 16x16 (1x1 em unidades de bloco).
constexpr QuadDef CUBE_QUADS[6] = {
    // TOPO (+Y): U=+X, V=+Z
    { {0,1,1,0}, {1,1,1,1}, {0,0,1,1}, {0,1,1,0}, {0,0,1,1},
      TexSlot::Topo, face_index::TOPO, face_index::TOPO, false },
    // BASE (-Y): U=+X, V=-Z
    { {0,1,1,0}, {0,0,0,0}, {1,1,0,0}, {0,1,1,0}, {0,0,1,1},
      TexSlot::Base, face_index::BASE, face_index::BASE, false },
    // LESTE (+X): U=-Z, V=-Y
    { {1,1,1,1}, {0,0,1,1}, {1,0,0,1}, {0,1,1,0}, {0,0,1,1},
      TexSlot::Leste, face_index::LESTE, face_index::LESTE, false },
    // OESTE (-X): U=+Z, V=-Y
    { {0,0,0,0}, {0,0,1,1}, {0,1,1,0}, {0,1,1,0}, {0,0,1,1},
      TexSlot::Oeste, face_index::OESTE, face_index::OESTE, false },
    // SUL (+Z): U=-X, V=-Y
    { {1,0,0,1}, {0,0,1,1}, {1,1,1,1}, {0,1,1,0}, {0,0,1,1},
      TexSlot::Sul, face_index::SUL, face_index::SUL, false },
    // NORTE (-Z): U=+X, V=-Y
    { {0,1,1,0}, {0,0,1,1}, {0,0,0,0}, {0,1,1,0}, {0,0,1,1},
      TexSlot::Norte, face_index::NORTE, face_index::NORTE, false },
};

// Modelo CRUZ: 2 quads verticais em diagonal formando um X, dupla face, sem culling.
constexpr QuadDef CROSS_QUADS[2] = {
    // Diagonal (0,0,0) -> (1,1,1)
    { {0,1,1,0}, {0,0,1,1}, {0,1,1,0}, {0,1,1,0}, {0,0,1,1},
      TexSlot::Unica, face_index::CRUZ, -1, true },
    // Diagonal (1,0,0) -> (0,1,1)
    { {1,0,0,1}, {0,0,1,1}, {0,1,1,0}, {0,1,1,0}, {0,0,1,1},
      TexSlot::Unica, face_index::CRUZ, -1, true },
};

inline int resolve_tex_layer(const BlockInfo& info, TexSlot slot) {
    switch (slot) {
        case TexSlot::Topo:  return info.texTop;
        case TexSlot::Base:  return info.texBottom;
        case TexSlot::Leste: return info.texEast;
        case TexSlot::Oeste: return info.texWest;
        case TexSlot::Sul:   return info.texSouth;
        case TexSlot::Norte: return info.texNorth;
        case TexSlot::Unica: return info.texUnique;
    }
    return info.texUnique;
}

inline std::uint16_t vertex_light(const Chunk& chunk, int /*lx*/, int /*ly*/,
                                  int /*lz*/) {
    (void)chunk;
    return 0;
}

// Produto vetorial (b - a) x (c - a). Usado para descobrir o winding.
struct IVec3 { int x, y, z; };

inline IVec3 sub(const IVec3& a, const IVec3& b) {
    return IVec3{ a.x - b.x, a.y - b.y, a.z - b.z };
}
inline IVec3 cross(const IVec3& a, const IVec3& b) {
    return IVec3{
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
}
inline int dot(const IVec3& a, const IVec3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

inline void emit_quad(const Chunk& chunk, int lx, int ly, int lz,
                      const QuadDef& q, int layer,
                      BlockTransparency transp, bool no_shadow,
                      MeshData& out) {
    std::vector<Vertex>* verts_ptr = &out.opaque_vertices;
    std::vector<std::uint32_t>* idx_ptr = &out.opaque_indices;
    if (transp == BlockTransparency::Recortada) {
        verts_ptr = &out.cutout_vertices;
        idx_ptr   = &out.cutout_indices;
    } else if (transp == BlockTransparency::Translucida) {
        verts_ptr = &out.transparent_vertices;
        idx_ptr   = &out.transparent_indices;
    }
    std::vector<Vertex>&        verts = *verts_ptr;
    std::vector<std::uint32_t>& idx   = *idx_ptr;

    const std::uint32_t base = (std::uint32_t)verts.size();
    for (int k = 0; k < 4; ++k) {
        Vertex v;
        v.pos_x   = (std::uint8_t)(lx + q.cx[k]);
        v.pos_y   = (std::uint8_t)(ly + q.cy[k]);
        v.pos_z   = (std::uint8_t)(lz + q.cz[k]);
        v.face_uv = pack_face_uv(q.light_dir, q.cu[k], q.cv[k], no_shadow);
        v.layer   = (std::uint8_t)layer;
        v.light   = vertex_light(chunk, lx, ly, lz);
        verts.push_back(v);
    }

    if (q.double_sided) {
        // Emite os dois enrolamentos para backface culling permanecer ligado.
        idx.push_back(base + 0);
        idx.push_back(base + 1);
        idx.push_back(base + 2);
        idx.push_back(base + 0);
        idx.push_back(base + 2);
        idx.push_back(base + 3);

        idx.push_back(base + 0);
        idx.push_back(base + 2);
        idx.push_back(base + 1);
        idx.push_back(base + 0);
        idx.push_back(base + 3);
        idx.push_back(base + 2);
        return;
    }

    // Descobre o winding da ordem 0,1,2,3 comparando o produto vetorial dos
    // tres primeiros cantos com a normal da face.
    const FaceDir& f = FACE_DIRS[q.light_dir];
    const IVec3 p0{ q.cx[0], q.cy[0], q.cz[0] };
    const IVec3 p1{ q.cx[1], q.cy[1], q.cz[1] };
    const IVec3 p2{ q.cx[2], q.cy[2], q.cz[2] };
    const IVec3 normal{ f.dx, f.dy, f.dz };
    const IVec3 n = cross(sub(p1, p0), sub(p2, p0));
    const bool ccw = dot(n, normal) > 0;

    if (ccw) {
        idx.push_back(base + 0);
        idx.push_back(base + 1);
        idx.push_back(base + 2);
        idx.push_back(base + 0);
        idx.push_back(base + 2);
        idx.push_back(base + 3);
    } else {
        idx.push_back(base + 0);
        idx.push_back(base + 2);
        idx.push_back(base + 1);
        idx.push_back(base + 0);
        idx.push_back(base + 3);
        idx.push_back(base + 2);
    }
}

} // namespace

// ---------------------------------------------------------------------------
// neighbor_block
// ---------------------------------------------------------------------------

BlockID Mesher::neighbor_block(const Chunk& self,
                               const Chunk* const neighbors[6],
                               int lx, int ly, int lz,
                               int face) const {
    const FaceDir& f = FACE_DIRS[face];
    const int S = world_const::CHUNK_SIZE;
    int nx = lx + f.dx;
    int ny = ly + f.dy;
    int nz = lz + f.dz;

    if (nx >= 0 && nx < S && ny >= 0 && ny < S && nz >= 0 && nz < S) {
        return (BlockID)self.get(nx, ny, nz);
    }

    const Chunk* nb = neighbors[face];
    if (!nb) return block_id::AR;

    if (nx < 0) nx = S - 1; else if (nx >= S) nx = 0;
    if (ny < 0) ny = S - 1; else if (ny >= S) ny = 0;
    if (nz < 0) nz = S - 1; else if (nz >= S) nz = 0;
    return (BlockID)nb->get(nx, ny, nz);
}

// ---------------------------------------------------------------------------
// build_chunk_mesh
// ---------------------------------------------------------------------------

MeshData Mesher::build_chunk_mesh(const World& world, const ChunkPos& cp) const {
    MeshData out;
    const Chunk* chunk = world.get_chunk(cp);
    if (!chunk) return out;

    const int S = world_const::CHUNK_SIZE;

    // Cache dos 6 vizinhos de face na ordem de face_index:
    // 0=TOPO(+Y), 1=BASE(-Y), 2=LESTE(+X), 3=OESTE(-X), 4=SUL(+Z), 5=NORTE(-Z).
    const Chunk* neighbors[6] = {
        (cp.y + 1 < world_const::CHUNKS_Y) ? world.get_chunk({cp.x, (std::int16_t)(cp.y + 1), cp.z}) : nullptr,
        (cp.y - 1 >= 0)                    ? world.get_chunk({cp.x, (std::int16_t)(cp.y - 1), cp.z}) : nullptr,
        world.get_chunk({(std::int16_t)(cp.x + 1), cp.y, cp.z}),
        world.get_chunk({(std::int16_t)(cp.x - 1), cp.y, cp.z}),
        world.get_chunk({cp.x, cp.y, (std::int16_t)(cp.z + 1)}),
        world.get_chunk({cp.x, cp.y, (std::int16_t)(cp.z - 1)}),
    };

    const BlockID agua_id = block_id_or("agua");

    for (int ly = 0; ly < S; ++ly) {
        for (int lz = 0; lz < S; ++lz) {
            for (int lx = 0; lx < S; ++lx) {
                const BlockID id = (BlockID)chunk->get(lx, ly, lz);
                if (id == block_id::AR) continue;

                const BlockInfo& info = block_info(id);
                if (info.modelo == BlockModel::Nenhum) continue;

                if (info.emits_light()) {
                    int wx = 0, wy = 0, wz = 0;
                    chunk_local_to_world(cp, lx, ly, lz, wx, wy, wz);
                    out.lights.push_back(PointLight{
                        (float)wx + 0.5f,
                        (float)wy + 0.5f,
                        (float)wz + 0.5f,
                        info.lightR,
                        info.lightG,
                        info.lightB
                    });
                }

                const QuadDef* quads = nullptr;
                int quad_count = 0;
                if (info.modelo == BlockModel::Cubo) {
                    quads = CUBE_QUADS;
                    quad_count = 6;
                } else if (info.modelo == BlockModel::Cruz) {
                    quads = CROSS_QUADS;
                    quad_count = 2;
                }

                const bool no_shadow = !info.projetaSombra;
                for (int qi = 0; qi < quad_count; ++qi) {
                    const QuadDef& q = quads[qi];
                    if (q.cull_dir >= 0) {
                        const BlockID nb = neighbor_block(*chunk, neighbors, lx, ly, lz, q.cull_dir);
                        const BlockInfo& ninfo = block_info(nb);

                        bool occluded = false;
                        if (ninfo.ocluiVizinhos) {
                            occluded = true;
                        } else if (info.cullaIguais && nb == id) {
                            occluded = true;
                        } else if (id == agua_id && ninfo.transparencia == BlockTransparency::Translucida) {
                            occluded = true;
                        } else if (id == agua_id && ninfo.submerso) {
                            occluded = true;
                        }
                        if (occluded) continue;
                    }

                    const int layer = resolve_tex_layer(info, q.tex_slot);
                    emit_quad(*chunk, lx, ly, lz, q, layer,
                              info.transparencia, no_shadow, out);
                }
            }
        }
    }

    return out;
}

// ---------------------------------------------------------------------------
// compute_affected_chunks
// ---------------------------------------------------------------------------

void Mesher::compute_affected_chunks(const World& /*world*/,
                                     int wx, int wy, int wz,
                                     std::vector<ChunkPos>& out) const {
    out.clear();
    if (wy < 0 || wy >= world_const::WORLD_HEIGHT) return;

    const ChunkPos cp = world_to_chunk(wx, wy, wz);
    out.push_back(cp);

    const int wx_n[6] = { wx, wx, wx - 1, wx + 1, wx, wx };
    const int wy_n[6] = { wy - 1, wy + 1, wy, wy, wy, wy };
    const int wz_n[6] = { wz, wz, wz, wz, wz - 1, wz + 1 };
    for (int i = 0; i < 6; ++i) {
        if (wy_n[i] < 0 || wy_n[i] >= world_const::WORLD_HEIGHT) continue;
        ChunkPos n = world_to_chunk(wx_n[i], wy_n[i], wz_n[i]);
        bool dup = false;
        for (const auto& e : out) if (e == n) { dup = true; break; }
        if (!dup) out.push_back(n);
    }
}