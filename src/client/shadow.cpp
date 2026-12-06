#include "shadow.h"
#include "shaders.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <cmath>
#include <cstdio>

ShadowMap::~ShadowMap() {
    destroy();
}

bool ShadowMap::init(const Config& cfg) {
    destroy();

    resolution_  = cfg.shadow_resolution;
    half_extent_ = cfg.shadow_range_blocks;
    hysteresis_  = cfg.shadow_hysteresis;
    texel_world_ = (2.0f * half_extent_) / (float)resolution_;

    prog_ = shader_load("assets/shaders/shadow.vert", "assets/shaders/shadow.frag");
    if (!prog_) return false;

    u_light_vp_  = glGetUniformLocation(prog_, "u_light_vp");
    u_chunk_rel_ = glGetUniformLocation(prog_, "u_chunk_rel");

    glGenTextures(1, &depth_tex_);
    glBindTexture(GL_TEXTURE_2D, depth_tex_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24,
                 resolution_, resolution_, 0,
                 GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    // Sem PCF (secao 5.5): GL_NEAREST mantem bordas alinhadas aos texels.
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    const float border[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, border);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    glBindTexture(GL_TEXTURE_2D, 0);

    glGenFramebuffers(1, &fbo_);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depth_tex_, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);

    const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    if (status != GL_FRAMEBUFFER_COMPLETE) {
        std::fprintf(stderr, "[shadow] FBO incompleto (status 0x%x)\n", (unsigned)status);
        destroy();
        return false;
    }

    dirty_         = true;
    has_valid_     = false;
    last_sun_step_ = -1;
    redraw_count_  = 0;
    return true;
}

void ShadowMap::destroy() {
    if (fbo_)       { glDeleteFramebuffers(1, &fbo_); fbo_ = 0; }
    if (depth_tex_) { glDeleteTextures(1, &depth_tex_); depth_tex_ = 0; }
    if (prog_)      { shader_destroy(prog_); prog_ = 0; }
    u_light_vp_  = -1;
    u_chunk_rel_ = -1;
    has_valid_   = false;
    dirty_       = true;
}

void ShadowMap::notify_chunk_changed(const ChunkPos& cp) {
    if (!has_valid_) {
        dirty_ = true;
        return;
    }
    const float S = (float)world_const::CHUNK_SIZE;
    const glm::vec3 mn((float)cp.x * S - shadow_center_.x,
                       (float)cp.y * S - shadow_center_.y,
                       (float)cp.z * S - shadow_center_.z);
    const glm::vec3 mx = mn + glm::vec3(S);
    if (aabb_in_frustum(light_frustum_, mn, mx)) {
        dirty_ = true;
    }
}

bool ShadowMap::needs_redraw(const glm::vec3& player_pos,
                             int sun_step,
                             const glm::vec3& sun_dir) const {
    if (!fbo_ || !prog_) return false;
    if (sun_dir.y <= 0.0f) return false;
    if (dirty_ || !has_valid_) return true;
    if (sun_step != last_sun_step_) return true;

    const glm::vec3 d = player_pos - anchor_;
    if (glm::dot(d, d) > hysteresis_ * hysteresis_) return true;

    return false;
}

void ShadowMap::begin_pass(const glm::vec3& player_pos,
                           int sun_step,
                           const glm::vec3& sun_dir) {
    const glm::vec3 L = glm::normalize(sun_dir);
    const glm::vec3 world_up = (std::abs(L.y) > 0.99f)
        ? glm::vec3(0.0f, 0.0f, 1.0f)
        : glm::vec3(0.0f, 1.0f, 0.0f);

    // Arredonda o centro do volume em espaco de luz para multiplos de 1/16 de bloco
    // (texel_world_), estabilizando as sombras ao mover a camera (secao 5.5).
    const glm::mat4 light_rot = glm::lookAt(glm::vec3(0.0f), -L, world_up);
    glm::vec4 lp = light_rot * glm::vec4(player_pos, 1.0f);
    lp.x = std::floor(lp.x / texel_world_) * texel_world_;
    lp.y = std::floor(lp.y / texel_world_) * texel_world_;
    lp.z = std::floor(lp.z / texel_world_) * texel_world_;

    shadow_center_ = glm::vec3(glm::transpose(light_rot) * lp);
    anchor_        = player_pos;
    last_sun_step_ = sun_step;
    dirty_         = false;
    has_valid_     = true;
    ++redraw_count_;

    // Matriz ortografica relativa a shadow_center_ (distancia 256 na direcao do sol).
    const float light_dist = 256.0f;
    const glm::mat4 light_view = glm::lookAt(L * light_dist, glm::vec3(0.0f), world_up);
    const glm::mat4 light_proj = glm::ortho(-half_extent_, half_extent_,
                                            -half_extent_, half_extent_,
                                            0.0f, light_dist * 2.0f);
    light_vp_      = light_proj * light_view;
    light_frustum_ = extract_frustum(light_vp_);

    glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
    glViewport(0, 0, resolution_, resolution_);
    glClear(GL_DEPTH_BUFFER_BIT);

    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glEnable(GL_CULL_FACE);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.5f, 2.0f);
}

void ShadowMap::bind_shader() const {
    glUseProgram(prog_);
    glUniformMatrix4fv(u_light_vp_, 1, GL_FALSE, glm::value_ptr(light_vp_));
}

void ShadowMap::set_chunk_rel(const glm::vec3& rel) const {
    glUniform3fv(u_chunk_rel_, 1, glm::value_ptr(rel));
}

void ShadowMap::end_pass(int fb_w, int fb_h) const {
    glDisable(GL_POLYGON_OFFSET_FILL);
    glUseProgram(0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, fb_w, fb_h);
}
