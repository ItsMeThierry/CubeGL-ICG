#pragma once

#include "blocks.h"
#include "renderer.h"

#include <glad/glad.h>
#include <glm/glm.hpp>

#include <random>
#include <vector>

// Sistema simples de particulas 2D (billboard) ao quebrar blocos, sem colisao.
// Roda na thread principal (contexto OpenGL).
class ParticleSystem {
public:
    ParticleSystem() = default;
    ~ParticleSystem();

    ParticleSystem(const ParticleSystem&) = delete;
    ParticleSystem& operator=(const ParticleSystem&) = delete;

    bool init();
    void destroy();

    void spawn_block_break(int bx, int by, int bz, BlockID id);
    void update(float dt);
    void draw(const glm::mat4& view, const glm::mat4& proj,
              const glm::vec3& cam_pos, GLuint atlas_tex,
              const LightingParams& lp);

private:
    struct Particle {
        glm::vec3 pos{0.0f};
        glm::vec3 vel{0.0f};
        float     life     = 0.0f;
        float     max_life = 1.0f;
        float     size     = 0.1f;
        glm::vec4 uv_rect{0.0f, 0.0f, 0.25f, 0.25f};
        float     layer    = 0.0f;
        float     emissive = 0.0f;
    };

    struct InstanceData {
        glm::vec3 pos_rel;
        float     size;
        glm::vec4 uv_rect;
        float     layer;
        float     emissive;
    };

    GLuint prog_         = 0;
    GLuint vao_          = 0;
    GLuint quad_vbo_     = 0;
    GLuint instance_vbo_ = 0;

    GLint u_view_rot_    = -1;
    GLint u_proj_        = -1;
    GLint u_cam_right_   = -1;
    GLint u_cam_up_      = -1;
    GLint u_atlas_       = -1;
    GLint u_light_color_ = -1;

    std::vector<Particle>     particles_;
    std::vector<InstanceData> instance_buf_;
    std::mt19937              rng_{0x5EED1234u};
};
