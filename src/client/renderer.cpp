// src/client/renderer.cpp
#include "renderer.h"
#include "blocks.h"
#include "frustum.h"
#include "shadow.h"
#include "shaders.h"
#include "textures.h"
#include "config.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

// ===========================================================================
// ChunkRenderer
// ===========================================================================

ChunkRenderer::ChunkRenderer() = default;
ChunkRenderer::~ChunkRenderer() { destroy(); }

bool ChunkRenderer::init(const char* chunk_vert_path,
                         const char* chunk_frag_path,
                         const Config& cfg) {
    max_lights_per_chunk_ = std::clamp(cfg.lights_per_chunk, 0, 16);
    lantern_radius_       = cfg.lantern_radius;
    lantern_intensity_    = cfg.lantern_intensity;

    prog_ = shader_load(chunk_vert_path, chunk_frag_path);
    if (!prog_) return false;

    prog_cutout_ = shader_load(chunk_vert_path, chunk_frag_path, "#define ALPHA_TEST");
    if (!prog_cutout_) {
        shader_destroy(prog_);
        prog_ = 0;
        return false;
    }

    tex_array_ = texture_array_build_from_registry(cfg.texels_per_block, cfg.save_atlas_debug);
    if (!tex_array_) {
        std::fprintf(stderr, "[chunk_renderer] falha ao montar atlas de texturas\n");
        shader_destroy(prog_cutout_);
        shader_destroy(prog_);
        prog_cutout_ = 0;
        prog_ = 0;
        return false;
    }

    float emissive_table[block_id::MAX_TEXTURES] = {};
    const auto& tex_layers = block_texture_layers();
    for (size_t i = 0; i < tex_layers.size() && i < (size_t)block_id::MAX_TEXTURES; ++i) {
        emissive_table[i] = tex_layers[i].emissao;
    }

    int water_layer = -1;
    int glass_layer = -1;
    int ice_layer   = -1;
    BlockID bid = block_id::AR;
    if (block_find_id("agua", bid)) {
        const BlockInfo& bi = block_info(bid);
        if (bi.modelo != BlockModel::Nenhum) water_layer = (int)bi.texTop;
    }
    if (block_find_id("vidro", bid)) {
        const BlockInfo& bi = block_info(bid);
        if (bi.modelo != BlockModel::Nenhum) glass_layer = (int)bi.texTop;
    }
    if (block_find_id("gelo", bid)) {
        const BlockInfo& bi = block_info(bid);
        if (bi.modelo != BlockModel::Nenhum) ice_layer = (int)bi.texTop;
    }

    query_uniforms(prog_, uni_, emissive_table, water_layer, glass_layer, ice_layer);
    query_uniforms(prog_cutout_, uni_cutout_, emissive_table, water_layer, glass_layer, ice_layer);

    return true;
}

void ChunkRenderer::query_uniforms(GLuint prog, Uniforms& uni,
                                   const float* emissive_table,
                                   int water_layer, int glass_layer, int ice_layer) {
    uni.model            = glGetUniformLocation(prog, "u_model");
    uni.view             = glGetUniformLocation(prog, "u_view");
    uni.proj             = glGetUniformLocation(prog, "u_proj");
    uni.chunk_origin     = glGetUniformLocation(prog, "u_chunk_origin");
    uni.sun_dir          = glGetUniformLocation(prog, "u_sun_dir");
    uni.sun_color        = glGetUniformLocation(prog, "u_sun_color");
    uni.ambient_color    = glGetUniformLocation(prog, "u_ambient_color");
    uni.ambient_min      = glGetUniformLocation(prog, "u_ambient_min");
    uni.fog_start        = glGetUniformLocation(prog, "u_fog_start");
    uni.fog_end          = glGetUniformLocation(prog, "u_fog_end");
    uni.fog_color        = glGetUniformLocation(prog, "u_fog_color");
    uni.face_shading     = glGetUniformLocation(prog, "u_face_shading");
    uni.emissive         = glGetUniformLocation(prog, "u_emissive");
    uni.water_layer      = glGetUniformLocation(prog, "u_water_layer");
    uni.glass_layer      = glGetUniformLocation(prog, "u_glass_layer");
    uni.ice_layer        = glGetUniformLocation(prog, "u_ice_layer");
    uni.pixel_lock         = glGetUniformLocation(prog, "u_pixel_lock");
    uni.texels_per_block   = glGetUniformLocation(prog, "u_texels_per_block");
    uni.tex_array          = glGetUniformLocation(prog, "u_atlas");
    uni.shadow             = glGetUniformLocation(prog, "u_shadow");
    uni.shadows_enabled    = glGetUniformLocation(prog, "u_shadows_enabled");
    uni.light_vp           = glGetUniformLocation(prog, "u_light_vp");
    uni.shadow_center      = glGetUniformLocation(prog, "u_shadow_center");
    uni.shadow_half_extent = glGetUniformLocation(prog, "u_shadow_half_extent");
    uni.shadow_bias        = glGetUniformLocation(prog, "u_shadow_bias");
    uni.heightmap          = glGetUniformLocation(prog, "u_heightmap");
    uni.heightmap_size     = glGetUniformLocation(prog, "u_heightmap_size");
    uni.light_count        = glGetUniformLocation(prog, "u_light_count");
    uni.light_pos          = glGetUniformLocation(prog, "u_light_pos");
    uni.light_color        = glGetUniformLocation(prog, "u_light_color");
    uni.lantern_radius     = glGetUniformLocation(prog, "u_lantern_radius");
    uni.lantern_intensity  = glGetUniformLocation(prog, "u_lantern_intensity");

    glUseProgram(prog);
    glUniform1i(uni.tex_array, 0);
    glUniform1i(uni.shadow, 1);
    glUniform1i(uni.heightmap, 2);
    glUniform1fv(uni.emissive, block_id::MAX_TEXTURES, emissive_table);
    glUniform1i(uni.water_layer, water_layer);
    glUniform1i(uni.glass_layer, glass_layer);
    glUniform1i(uni.ice_layer, ice_layer);
    glUseProgram(0);
}

void ChunkRenderer::destroy() {
    for (auto& kv : chunks_) {
        destroy_mesh(kv.second.opaque);
        destroy_mesh(kv.second.cutout);
        destroy_mesh(kv.second.transparent);
    }
    chunks_.clear();
    if (tex_array_)   { glDeleteTextures(1, &tex_array_); tex_array_ = 0; }
    if (prog_cutout_) { shader_destroy(prog_cutout_); prog_cutout_ = 0; }
    if (prog_)        { shader_destroy(prog_); prog_ = 0; }
}

void ChunkRenderer::destroy_mesh(GpuMesh& m) {
    if (m.ebo) { glDeleteBuffers(1, &m.ebo); m.ebo = 0; }
    if (m.vbo) { glDeleteBuffers(1, &m.vbo); m.vbo = 0; }
    if (m.vao) { glDeleteVertexArrays(1, &m.vao); m.vao = 0; }
    m.index_count = 0;
    m.valid = false;
}

void ChunkRenderer::upload_one(GpuMesh& m,
                               const std::vector<Vertex>& verts,
                               const std::vector<std::uint32_t>& idx) {
    // Se nao ha geometria, libera o mesh antigo.
    if (verts.empty() || idx.empty()) {
        destroy_mesh(m);
        return;
    }

    if (!m.vao) glGenVertexArrays(1, &m.vao);
    if (!m.vbo) glGenBuffers(1, &m.vbo);
    if (!m.ebo) glGenBuffers(1, &m.ebo);

    glBindVertexArray(m.vao);

    glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
    glBufferData(GL_ARRAY_BUFFER,
                 (GLsizeiptr)(verts.size() * sizeof(Vertex)),
                 verts.data(), GL_STATIC_DRAW);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                 (GLsizeiptr)(idx.size() * sizeof(std::uint32_t)),
                 idx.data(), GL_STATIC_DRAW);

    const GLsizei stride = (GLsizei)sizeof(Vertex);
    // pos (u8vec3) como inteiro
    glEnableVertexAttribArray(0);
    glVertexAttribIPointer(0, 3, GL_UNSIGNED_BYTE, stride,
                           (void*)offsetof(Vertex, pos_x));
    // face_and_corner (u8) como inteiro
    glEnableVertexAttribArray(1);
    glVertexAttribIPointer(1, 1, GL_UNSIGNED_BYTE, stride,
                           (void*)offsetof(Vertex, face_uv));
    // layer (u8) como inteiro
    glEnableVertexAttribArray(2);
    glVertexAttribIPointer(2, 1, GL_UNSIGNED_BYTE, stride,
                           (void*)offsetof(Vertex, layer));

    glBindVertexArray(0);

    m.index_count = (GLuint)idx.size();
    m.valid = true;
}

void ChunkRenderer::upload_mesh(const ChunkMeshUpdate& up) {
    const bool is_new = (chunks_.find(up.pos) == chunks_.end());
    ChunkGpu& g = chunks_[up.pos];
    upload_one(g.opaque, up.opaque_vertices, up.opaque_indices);
    upload_one(g.cutout, up.cutout_vertices, up.cutout_indices);
    upload_one(g.transparent, up.transparent_vertices,
               up.transparent_indices);

    if (is_new || g.own_lights != up.lights) {
        g.own_lights = up.lights;
        mark_neighbors_lights_dirty(up.pos);
    }
}

void ChunkRenderer::unload_chunk(const ChunkPos& cp) {
    auto it = chunks_.find(cp);
    if (it == chunks_.end()) return;
    if (!it->second.own_lights.empty()) {
        mark_neighbors_lights_dirty(cp);
    }
    destroy_mesh(it->second.opaque);
    destroy_mesh(it->second.cutout);
    destroy_mesh(it->second.transparent);
    chunks_.erase(it);
}

void ChunkRenderer::mark_neighbors_lights_dirty(const ChunkPos& cp) {
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dz = -1; dz <= 1; ++dz) {
            for (int dx = -1; dx <= 1; ++dx) {
                ChunkPos n{ (std::int16_t)(cp.x + dx),
                            (std::int16_t)(cp.y + dy),
                            (std::int16_t)(cp.z + dz) };
                auto it = chunks_.find(n);
                if (it != chunks_.end()) {
                    it->second.lights_dirty = true;
                }
            }
        }
    }
}

void ChunkRenderer::rebuild_chunk_lights(const ChunkPos& cp, ChunkGpu& g) {
    g.nearby_lights.clear();
    g.lights_dirty = false;
    if (max_lights_per_chunk_ <= 0) return;

    const float S  = (float)world_const::CHUNK_SIZE;
    const float r2 = lantern_radius_ * lantern_radius_;
    const glm::vec3 mn((float)cp.x * S, (float)cp.y * S, (float)cp.z * S);
    const glm::vec3 mx = mn + glm::vec3(S);
    const glm::vec3 center = mn + glm::vec3(S * 0.5f);

    for (int dy = -1; dy <= 1; ++dy) {
        for (int dz = -1; dz <= 1; ++dz) {
            for (int dx = -1; dx <= 1; ++dx) {
                ChunkPos n{ (std::int16_t)(cp.x + dx),
                            (std::int16_t)(cp.y + dy),
                            (std::int16_t)(cp.z + dz) };
                auto it = chunks_.find(n);
                if (it == chunks_.end()) continue;

                for (const PointLight& L : it->second.own_lights) {
                    const float cx = std::clamp(L.x, mn.x, mx.x) - L.x;
                    const float cy = std::clamp(L.y, mn.y, mx.y) - L.y;
                    const float cz = std::clamp(L.z, mn.z, mx.z) - L.z;
                    if (cx * cx + cy * cy + cz * cz < r2) {
                        g.nearby_lights.push_back(L);
                    }
                }
            }
        }
    }

    if ((int)g.nearby_lights.size() > max_lights_per_chunk_) {
        std::sort(g.nearby_lights.begin(), g.nearby_lights.end(),
                  [&center](const PointLight& a, const PointLight& b) {
                      const glm::vec3 da(a.x - center.x, a.y - center.y, a.z - center.z);
                      const glm::vec3 db(b.x - center.x, b.y - center.y, b.z - center.z);
                      return glm::dot(da, da) < glm::dot(db, db);
                  });
        g.nearby_lights.resize((std::size_t)max_lights_per_chunk_);
    }
}

void ChunkRenderer::upload_chunk_lights(const Uniforms& uni, const ChunkPos& cp, ChunkGpu& g) {
    if (g.lights_dirty) {
        rebuild_chunk_lights(cp, g);
    }
    const int n = std::min((int)g.nearby_lights.size(), 16);
    glUniform1i(uni.light_count, n);
    if (n > 0) {
        glm::vec3 pos[16];
        glm::vec3 col[16];
        for (int i = 0; i < n; ++i) {
            pos[i] = glm::vec3(g.nearby_lights[i].x,
                               g.nearby_lights[i].y,
                               g.nearby_lights[i].z);
            col[i] = glm::vec3(g.nearby_lights[i].r,
                               g.nearby_lights[i].g,
                               g.nearby_lights[i].b);
        }
        glUniform3fv(uni.light_pos, n, glm::value_ptr(pos[0]));
        glUniform3fv(uni.light_color, n, glm::value_ptr(col[0]));
    }
}

void ChunkRenderer::apply_common_uniforms(const Uniforms& uni,
                                          const glm::mat4& view_rot,
                                          const glm::mat4& proj,
                                          const LightingParams& lp) {
    glUniformMatrix4fv(uni.view, 1, GL_FALSE, glm::value_ptr(view_rot));
    glUniformMatrix4fv(uni.proj, 1, GL_FALSE, glm::value_ptr(proj));
    glUniform3fv(uni.sun_dir, 1, glm::value_ptr(lp.sun_dir));
    glUniform3fv(uni.sun_color, 1, glm::value_ptr(lp.sun_color));
    glUniform3fv(uni.ambient_color, 1, glm::value_ptr(lp.ambient_color));
    glUniform1f(uni.ambient_min, lp.ambient_min);
    glUniform1f(uni.fog_start, lp.fog_start);
    glUniform1f(uni.fog_end, lp.fog_end);
    glUniform3fv(uni.fog_color, 1, glm::value_ptr(lp.fog_color));
    glUniform1i(uni.pixel_lock, lp.pixel_lock ? 1 : 0);
    glUniform1f(uni.texels_per_block, (float)lp.texels_per_block);
    glUniform1i(uni.shadows_enabled, (lp.shadows_enabled && lp.shadow_tex) ? 1 : 0);
    glUniformMatrix4fv(uni.light_vp, 1, GL_FALSE, glm::value_ptr(lp.light_vp));
    glUniform3fv(uni.shadow_center, 1, glm::value_ptr(lp.shadow_center));
    glUniform1f(uni.shadow_half_extent, lp.shadow_half_extent);
    glUniform1f(uni.shadow_bias, lp.shadow_bias);
    glUniform1i(uni.heightmap_size, lp.heightmap_size);
    glUniform1f(uni.lantern_radius, lantern_radius_);
    glUniform1f(uni.lantern_intensity, lantern_intensity_);

    float fs[6] = {
        lp.shading.topo, lp.shading.base, lp.shading.leste,
        lp.shading.oeste, lp.shading.sul, lp.shading.norte
    };
    glUniform1fv(uni.face_shading, 6, fs);
}

void ChunkRenderer::draw(const glm::mat4& view, const glm::mat4& proj,
                         const glm::vec3& cam_pos,
                         const LightingParams& lp) {
    if (!prog_ || !prog_cutout_) return;

    // Frustum em coordenadas de mundo, para o culling.
    glm::mat4 vp = proj * view;
    Frustum frustum = extract_frustum(vp);

    // View rotacional (sem translacao) para desenhar com deslocamento
    // relativo a camera.
    glm::mat4 view_rot = glm::mat4(glm::mat3(view));

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D_ARRAY, tex_array_);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, lp.shadow_tex);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, lp.heightmap_tex);
    glActiveTexture(GL_TEXTURE0);

    const float S = (float)world_const::CHUNK_SIZE;

    // -------- Passada 1: opacos --------
    last_drawn_opaque_ = 0;
    last_drawn_transparent_ = 0;

    glUseProgram(prog_);
    apply_common_uniforms(uni_, view_rot, proj, lp);

    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glEnable(GL_CULL_FACE);

    for (auto& kv : chunks_) {
        const ChunkPos& cp = kv.first;
        ChunkGpu& g = kv.second;
        if (!g.opaque.valid) continue;

        glm::vec3 origin((float)cp.x * S, (float)cp.y * S, (float)cp.z * S);
        glm::vec3 mn = origin;
        glm::vec3 mx = origin + glm::vec3(S);
        if (!aabb_in_frustum(frustum, mn, mx)) continue;

        ++last_drawn_opaque_;

        glm::mat4 model = glm::translate(glm::mat4(1.0f), origin - cam_pos);
        glUniformMatrix4fv(uni_.model, 1, GL_FALSE, glm::value_ptr(model));
        glUniform3fv(uni_.chunk_origin, 1, glm::value_ptr(origin));
        upload_chunk_lights(uni_, cp, g);

        glBindVertexArray(g.opaque.vao);
        glDrawElements(GL_TRIANGLES, (GLsizei)g.opaque.index_count,
                       GL_UNSIGNED_INT, nullptr);
    }

    // -------- Passada 2: recortados (alpha test) --------
    glUseProgram(prog_cutout_);
    apply_common_uniforms(uni_cutout_, view_rot, proj, lp);

    for (auto& kv : chunks_) {
        const ChunkPos& cp = kv.first;
        ChunkGpu& g = kv.second;
        if (!g.cutout.valid) continue;

        glm::vec3 origin((float)cp.x * S, (float)cp.y * S, (float)cp.z * S);
        glm::vec3 mn = origin;
        glm::vec3 mx = origin + glm::vec3(S);
        if (!aabb_in_frustum(frustum, mn, mx)) continue;

        glm::mat4 model = glm::translate(glm::mat4(1.0f), origin - cam_pos);
        glUniformMatrix4fv(uni_cutout_.model, 1, GL_FALSE, glm::value_ptr(model));
        glUniform3fv(uni_cutout_.chunk_origin, 1, glm::value_ptr(origin));
        upload_chunk_lights(uni_cutout_, cp, g);

        glBindVertexArray(g.cutout.vao);
        glDrawElements(GL_TRIANGLES, (GLsizei)g.cutout.index_count,
                       GL_UNSIGNED_INT, nullptr);
    }

    // -------- Passada 3: transparentes, ordenados do mais distante --------
    glUseProgram(prog_);
    transp_order_.clear();
    for (auto& kv : chunks_) {
        const ChunkPos& cp = kv.first;
        if (!kv.second.transparent.valid) continue;

        glm::vec3 origin((float)cp.x * S, (float)cp.y * S, (float)cp.z * S);
        glm::vec3 mn = origin;
        glm::vec3 mx = origin + glm::vec3(S);
        if (!aabb_in_frustum(frustum, mn, mx)) continue;

        glm::vec3 center = origin + glm::vec3(S * 0.5f);
        glm::vec3 d = center - cam_pos;
        float dist2 = glm::dot(d, d);
        transp_order_.push_back(TranspDraw{ dist2, cp, &kv.second });
    }

    last_drawn_transparent_ = (int)transp_order_.size();

    std::sort(transp_order_.begin(), transp_order_.end(),
              [](const TranspDraw& a, const TranspDraw& b) {
                  return a.dist2 > b.dist2; // mais distante primeiro
              });

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glEnable(GL_CULL_FACE);

    for (const auto& e : transp_order_) {
        glm::vec3 origin((float)e.pos.x * S, (float)e.pos.y * S, (float)e.pos.z * S);
        glm::mat4 model = glm::translate(glm::mat4(1.0f), origin - cam_pos);
        glUniformMatrix4fv(uni_.model, 1, GL_FALSE, glm::value_ptr(model));
        glUniform3fv(uni_.chunk_origin, 1, glm::value_ptr(origin));
        upload_chunk_lights(uni_, e.pos, *e.gpu);

        glBindVertexArray(e.gpu->transparent.vao);
        glDrawElements(GL_TRIANGLES, (GLsizei)e.gpu->transparent.index_count,
                       GL_UNSIGNED_INT, nullptr);
    }

    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glBindVertexArray(0);
    glUseProgram(0);
}

void ChunkRenderer::draw_shadow_pass(const ShadowMap& shadow) const {
    shadow.bind_shader();

    const float S = (float)world_const::CHUNK_SIZE;
    const glm::vec3& center = shadow.shadow_center();
    const Frustum&   fr     = shadow.light_frustum();

    for (const auto& kv : chunks_) {
        const ChunkPos& cp = kv.first;
        const GpuMesh&  op = kv.second.opaque;
        const GpuMesh&  cu = kv.second.cutout;
        if (!op.valid && !cu.valid) continue;

        const glm::vec3 rel_origin((float)cp.x * S - center.x,
                                   (float)cp.y * S - center.y,
                                   (float)cp.z * S - center.z);
        if (!aabb_in_frustum(fr, rel_origin, rel_origin + glm::vec3(S))) continue;

        shadow.set_chunk_rel(rel_origin);
        if (op.valid) {
            glBindVertexArray(op.vao);
            glDrawElements(GL_TRIANGLES, (GLsizei)op.index_count,
                           GL_UNSIGNED_INT, nullptr);
        }
        if (cu.valid) {
            glBindVertexArray(cu.vao);
            glDrawElements(GL_TRIANGLES, (GLsizei)cu.index_count,
                           GL_UNSIGNED_INT, nullptr);
        }
    }

    glBindVertexArray(0);
}