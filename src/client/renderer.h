#pragma once

#include "messages.h"
#include "types.h"
#include "config.h"

#include <glad/glad.h>
#include <glm/glm.hpp>

#include <unordered_map>
#include <vector>
#include <cstdint>

class ShadowMap;

struct LightingParams {
    glm::vec3 sun_dir{0.0f, 1.0f, 0.0f};
    glm::vec3 sun_color{1.0f, 1.0f, 1.0f};
    glm::vec3 ambient_color{0.6f, 0.7f, 0.8f};
    float     ambient_min = 0.04f;
    float     fog_start = 1e9f;
    float     fog_end = 1e9f + 1.0f;
    glm::vec3 fog_color{0.75f, 0.89f, 1.0f};
    FaceShading shading{};
    bool      pixel_lock = true;
    int       texels_per_block = 16;
    GLuint    heightmap_tex = 0;
    int       heightmap_size = 0;
    bool      shadows_enabled = true;
    GLuint    shadow_tex = 0;
    glm::mat4 light_vp{1.0f};
    glm::vec3 shadow_center{0.0f};
    float     shadow_half_extent = 64.0f;
    float     shadow_bias = 1.0f / 16.0f;
};

// ---------------------------------------------------------------------------
// Renderer dos chunks. Um VAO/VBO/EBO por mesh (opaco e transparente) por
// chunk. Faz upload a partir de ChunkMeshUpdate, libera em ChunkUnload e
// desenha com frustum culling.
//
// Roda SOMENTE na thread principal (contexto OpenGL).
// ---------------------------------------------------------------------------
class ChunkRenderer {
public:
    ChunkRenderer();
    ~ChunkRenderer();

    ChunkRenderer(const ChunkRenderer&) = delete;
    ChunkRenderer& operator=(const ChunkRenderer&) = delete;

    // Compila chunk.vert/chunk.frag e monta o atlas unico (GL_TEXTURE_2D_ARRAY)
    // a partir das texturas registradas pelos JSONs de blocos.
    bool init(const char* chunk_vert_path,
              const char* chunk_frag_path,
              const Config& cfg);

    void destroy();

    // Sobe um mesh novo para o chunk (substitui o anterior, se existir).
    // Faz upload dos vetores de Vertex e dos indices.
    void upload_mesh(const ChunkMeshUpdate& up);

    // Libera os buffers de um chunk (ChunkUnload).
    void unload_chunk(const ChunkPos& cp);

    // Desenha todos os chunks, em tres passadas:
    //   1. opacos (depth write on, sem blend);
    //   2. recortados (alpha test, depth write on, sem blend);
    //   3. transparentes, ordenados do mais distante ao mais proximo (depth
    //      write off, blend on).
    // Aplica frustum culling por AABB de chunk.
    // `cam_pos` e a posicao do jogador (do snapshot); o deslocamento relativo
    // por chunk e (chunk_origem - cam_pos) para manter precisao numerica.
    void draw(const glm::mat4& view, const glm::mat4& proj,
              const glm::vec3& cam_pos,
              const LightingParams& lp);

    // Passe de sombra: desenha os meshes opacos e recortados no FBO de profundidade.
    void draw_shadow_pass(const ShadowMap& shadow) const;

    // Quantos chunks passaram pelo frustum culling no ultimo frame (opacos e
    // transparentes). Usado no HUD para medir o culling.
    int last_frame_drawn() const             { return last_drawn_opaque_; }
    int last_frame_drawn_transparent() const { return last_drawn_transparent_; }
    GLuint atlas_tex() const                 { return tex_array_; }

private:
    struct GpuMesh {
        GLuint vao = 0;
        GLuint vbo = 0;
        GLuint ebo = 0;
        GLuint index_count = 0;
        bool   valid = false;
    };
    struct ChunkGpu {
        GpuMesh opaque;
        GpuMesh cutout;
        GpuMesh transparent;
        std::vector<PointLight> own_lights;
        std::vector<PointLight> nearby_lights;
        bool lights_dirty = true;
    };

    struct Uniforms;
    void destroy_mesh(GpuMesh& m);
    void upload_one(GpuMesh& m,
                    const std::vector<Vertex>& verts,
                    const std::vector<std::uint32_t>& idx);
    void mark_neighbors_lights_dirty(const ChunkPos& cp);
    void rebuild_chunk_lights(const ChunkPos& cp, ChunkGpu& g);
    void upload_chunk_lights(const Uniforms& uni, const ChunkPos& cp, ChunkGpu& g);
    void query_uniforms(GLuint prog, Uniforms& uni, const float* emissive_table,
                        int water_layer, int glass_layer, int ice_layer);
    void apply_common_uniforms(const Uniforms& uni,
                               const glm::mat4& view_rot,
                               const glm::mat4& proj,
                               const LightingParams& lp);

    GLuint prog_ = 0;
    GLuint prog_cutout_ = 0;
    GLuint tex_array_ = 0;

    int   max_lights_per_chunk_ = 8;
    float lantern_radius_       = 12.0f;
    float lantern_intensity_    = 1.5f;

    std::unordered_map<ChunkPos, ChunkGpu, ChunkPosHash> chunks_;

    // Cache de locais de uniform (evita glGetUniformLocation por frame).
    struct Uniforms {
        GLint model = -1;
        GLint view = -1;
        GLint proj = -1;
        GLint chunk_origin = -1;
        GLint sun_dir = -1;
        GLint sun_color = -1;
        GLint ambient_color = -1;
        GLint ambient_min = -1;
        GLint fog_start = -1;
        GLint fog_end = -1;
        GLint fog_color = -1;
        GLint face_shading = -1;
        GLint emissive = -1;
        GLint water_layer = -1;
        GLint glass_layer = -1;
        GLint ice_layer = -1;
        GLint pixel_lock = -1;
        GLint texels_per_block = -1;
        GLint tex_array = -1;
        GLint shadow = -1;
        GLint shadows_enabled = -1;
        GLint light_vp = -1;
        GLint shadow_center = -1;
        GLint shadow_half_extent = -1;
        GLint shadow_bias = -1;
        GLint heightmap = -1;
        GLint heightmap_size = -1;
        GLint light_count = -1;
        GLint light_pos = -1;
        GLint light_color = -1;
        GLint lantern_radius = -1;
        GLint lantern_intensity = -1;
    } uni_, uni_cutout_;

    struct TranspDraw {
        float dist2;
        ChunkPos pos;
        ChunkGpu* gpu;
    };
    std::vector<TranspDraw> transp_order_;

    int last_drawn_opaque_ = 0;
    int last_drawn_transparent_ = 0;
};
