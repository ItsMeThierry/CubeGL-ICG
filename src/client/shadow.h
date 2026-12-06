#pragma once

#include "config.h"
#include "frustum.h"
#include "types.h"

#include <glad/glad.h>
#include <glm/glm.hpp>

// Shadow map ortografico pixel-locked do sol (secao 5.5).
// Redesenhado apenas por eventos: mudanca de passo do sol, histerese de
// movimento do jogador ou carga/edicao/descarga de chunk dentro do volume.
class ShadowMap {
public:
    ShadowMap() = default;
    ~ShadowMap();

    ShadowMap(const ShadowMap&) = delete;
    ShadowMap& operator=(const ShadowMap&) = delete;

    bool init(const Config& cfg);
    void destroy();

    // Sinaliza que o volume precisa ser redesenhado (ex.: ao religar F5).
    void invalidate() { dirty_ = true; }

    // Notifica alteracao em um chunk (upload ou unload). So suja o shadow map
    // se a AABB do chunk intersectar o volume atual da luz.
    void notify_chunk_changed(const ChunkPos& cp);

    // Retorna true se algum evento da secao 5.5 exige redesenho neste frame.
    bool needs_redraw(const glm::vec3& player_pos,
                      int sun_step,
                      const glm::vec3& sun_dir) const;

    // Prepara FBO, matriz ortografica estabilizada por texel e estado GL.
    void begin_pass(const glm::vec3& player_pos,
                    int sun_step,
                    const glm::vec3& sun_dir);

    // Liga shader e atualiza o deslocamento relativo do chunk durante o passe.
    void bind_shader() const;
    void set_chunk_rel(const glm::vec3& rel) const;

    // Restaura framebuffer principal e viewport.
    void end_pass(int fb_w, int fb_h) const;

    GLuint           depth_tex() const      { return depth_tex_; }
    const glm::mat4& light_vp() const       { return light_vp_; }
    const glm::vec3& shadow_center() const  { return shadow_center_; }
    const Frustum&   light_frustum() const  { return light_frustum_; }
    float            half_extent() const    { return half_extent_; }
    float            texel_world() const    { return texel_world_; }
    int              redraw_count() const   { return redraw_count_; }

private:
    GLuint fbo_       = 0;
    GLuint depth_tex_ = 0;
    GLuint prog_      = 0;
    GLint  u_light_vp_  = -1;
    GLint  u_chunk_rel_ = -1;

    int   resolution_  = 2048;
    float half_extent_ = 64.0f;
    float hysteresis_  = 8.0f;
    float texel_world_ = 1.0f / 16.0f;

    glm::mat4 light_vp_{1.0f};
    Frustum   light_frustum_{};
    glm::vec3 shadow_center_{0.0f};
    glm::vec3 anchor_{0.0f};

    int  last_sun_step_ = -1;
    bool dirty_         = true;
    bool has_valid_     = false;
    int  redraw_count_  = 0;
};
