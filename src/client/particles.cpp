#include "particles.h"
#include "shaders.h"

#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cstddef>

namespace {

constexpr std::size_t MAX_PARTICLES         = 2048;
constexpr int         PARTICLES_PER_BLOCK   = 24;
constexpr float       GRAVITY               = 18.0f;
constexpr float       AIR_DRAG              = 1.8f;

float rand_range(std::mt19937& rng, float lo, float hi) {
    std::uniform_real_distribution<float> dist(lo, hi);
    return dist(rng);
}

int pick_block_layer(const BlockInfo& info, std::mt19937& rng) {
    const int layers[6] = {
        info.tex_top, info.tex_bottom,
        info.tex_east, info.tex_west,
        info.tex_south, info.tex_north
    };
    std::uniform_int_distribution<int> dist(0, 5);
    return layers[dist(rng)];
}

} // namespace

ParticleSystem::~ParticleSystem() {
    destroy();
}

bool ParticleSystem::init() {
    prog_ = shader_load("assets/shaders/particle.vert", "assets/shaders/particle.frag");
    if (!prog_) return false;

    u_view_rot_    = glGetUniformLocation(prog_, "u_view_rot");
    u_proj_        = glGetUniformLocation(prog_, "u_proj");
    u_cam_right_   = glGetUniformLocation(prog_, "u_cam_right");
    u_cam_up_      = glGetUniformLocation(prog_, "u_cam_up");
    u_atlas_       = glGetUniformLocation(prog_, "u_atlas");
    u_light_color_ = glGetUniformLocation(prog_, "u_light_color");

    // Quad unitario em triangle strip (4 vertices).
    const float quad_verts[] = {
        -0.5f, -0.5f,
         0.5f, -0.5f,
        -0.5f,  0.5f,
         0.5f,  0.5f,
    };

    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &quad_vbo_);
    glGenBuffers(1, &instance_vbo_);

    glBindVertexArray(vao_);

    // Attrib 0: a_quad (por vertice)
    glBindBuffer(GL_ARRAY_BUFFER, quad_vbo_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quad_verts), quad_verts, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), (void*)0);

    // Atributos 1..5: por instancia
    glBindBuffer(GL_ARRAY_BUFFER, instance_vbo_);
    glBufferData(GL_ARRAY_BUFFER, MAX_PARTICLES * sizeof(InstanceData), nullptr, GL_STREAM_DRAW);

    const GLsizei stride = (GLsizei)sizeof(InstanceData);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(InstanceData, pos_rel));
    glVertexAttribDivisor(1, 1);

    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(InstanceData, size));
    glVertexAttribDivisor(2, 1);

    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(InstanceData, uv_rect));
    glVertexAttribDivisor(3, 1);

    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4, 1, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(InstanceData, layer));
    glVertexAttribDivisor(4, 1);

    glEnableVertexAttribArray(5);
    glVertexAttribPointer(5, 1, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(InstanceData, emissive));
    glVertexAttribDivisor(5, 1);

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindVertexArray(0);

    glUseProgram(prog_);
    glUniform1i(u_atlas_, 0);
    glUseProgram(0);

    particles_.reserve(256);
    instance_buf_.reserve(256);
    return true;
}

void ParticleSystem::destroy() {
    if (instance_vbo_) { glDeleteBuffers(1, &instance_vbo_); instance_vbo_ = 0; }
    if (quad_vbo_)     { glDeleteBuffers(1, &quad_vbo_);     quad_vbo_ = 0; }
    if (vao_)          { glDeleteVertexArrays(1, &vao_);     vao_ = 0; }
    if (prog_)         { shader_destroy(prog_);              prog_ = 0; }
    particles_.clear();
    instance_buf_.clear();
}

void ParticleSystem::spawn_block_break(int bx, int by, int bz, BlockID id) {
    if (id == block_id::AR || id >= block_id::COUNT) return;

    const BlockInfo& info = block_info(id);
    const float emissive  = info.emits_light() ? 1.0f : 0.0f;
    const glm::vec3 center((float)bx + 0.5f, (float)by + 0.5f, (float)bz + 0.5f);

    for (int i = 0; i < PARTICLES_PER_BLOCK; ++i) {
        if (particles_.size() >= MAX_PARTICLES) {
            particles_.erase(particles_.begin());
        }

        Particle p;
        p.pos = glm::vec3(
            (float)bx + rand_range(rng_, 0.1f, 0.9f),
            (float)by + rand_range(rng_, 0.1f, 0.9f),
            (float)bz + rand_range(rng_, 0.1f, 0.9f)
        );

        glm::vec3 radial = p.pos - center;
        p.vel = glm::vec3(
            radial.x * rand_range(rng_, 3.0f, 6.0f) + rand_range(rng_, -1.2f, 1.2f),
            rand_range(rng_, 1.5f, 4.5f),
            radial.z * rand_range(rng_, 3.0f, 6.0f) + rand_range(rng_, -1.2f, 1.2f)
        );

        p.max_life = rand_range(rng_, 0.45f, 0.85f);
        p.life     = p.max_life;
        p.size     = rand_range(rng_, 0.08f, 0.16f);

        // Recorte aleatorio de 4x4 texels (0.25 x 0.25) dentro do tile 16x16.
        const float uv_size = 0.25f;
        p.uv_rect = glm::vec4(
            rand_range(rng_, 0.0f, 1.0f - uv_size),
            rand_range(rng_, 0.0f, 1.0f - uv_size),
            uv_size,
            uv_size
        );
        p.layer    = (float)pick_block_layer(info, rng_);
        p.emissive = emissive;

        particles_.push_back(p);
    }
}

void ParticleSystem::update(float dt) {
    if (dt <= 0.0f || particles_.empty()) return;

    const float drag = std::max(0.0f, 1.0f - AIR_DRAG * dt);
    for (std::size_t i = 0; i < particles_.size();) {
        Particle& p = particles_[i];
        p.life -= dt;
        if (p.life <= 0.0f) {
            particles_[i] = particles_.back();
            particles_.pop_back();
            continue;
        }
        p.vel.y -= GRAVITY * dt;
        p.vel.x *= drag;
        p.vel.z *= drag;
        p.pos   += p.vel * dt;
        ++i;
    }
}

void ParticleSystem::draw(const glm::mat4& view, const glm::mat4& proj,
                          const glm::vec3& cam_pos, GLuint atlas_tex,
                          const LightingParams& lp) {
    if (!prog_ || !vao_ || !atlas_tex || particles_.empty()) return;

    const std::size_t count = std::min(particles_.size(), MAX_PARTICLES);
    instance_buf_.resize(count);
    for (std::size_t i = 0; i < count; ++i) {
        const Particle& p = particles_[i];
        // Encolhe suavemente nos ultimos 25% de vida.
        const float t = std::clamp(p.life / p.max_life, 0.0f, 1.0f);
        const float scale = (t < 0.25f) ? (t / 0.25f) : 1.0f;

        instance_buf_[i] = InstanceData{
            p.pos - cam_pos,
            p.size * scale,
            p.uv_rect,
            p.layer,
            p.emissive
        };
    }

    const glm::mat4 view_rot = glm::mat4(glm::mat3(view));
    const glm::vec3 cam_right(view[0][0], view[1][0], view[2][0]);
    const glm::vec3 cam_up(view[0][1], view[1][1], view[2][1]);
    const glm::vec3 light_col =
        lp.ambient_color * 0.85f + lp.sun_color * std::max(lp.sun_dir.y, 0.0f);

    glUseProgram(prog_);
    glUniformMatrix4fv(u_view_rot_, 1, GL_FALSE, glm::value_ptr(view_rot));
    glUniformMatrix4fv(u_proj_, 1, GL_FALSE, glm::value_ptr(proj));
    glUniform3fv(u_cam_right_, 1, glm::value_ptr(cam_right));
    glUniform3fv(u_cam_up_, 1, glm::value_ptr(cam_up));
    glUniform3fv(u_light_color_, 1, glm::value_ptr(light_col));

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D_ARRAY, atlas_tex);

    glBindBuffer(GL_ARRAY_BUFFER, instance_vbo_);
    glBufferData(GL_ARRAY_BUFFER, MAX_PARTICLES * sizeof(InstanceData), nullptr, GL_STREAM_DRAW);
    glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)(count * sizeof(InstanceData)), instance_buf_.data());
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    glBindVertexArray(vao_);
    glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, (GLsizei)count);
    glBindVertexArray(0);

    glDisable(GL_BLEND);
    glUseProgram(0);
}
