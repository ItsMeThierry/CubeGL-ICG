#pragma once

#include <glad/glad.h>
#include <glm/glm.hpp>

// Contorno em wireframe (12 arestas) do bloco mirado pelo raycast (RF-23).
struct BlockOutline {
    GLuint program = 0;
    GLuint vao = 0;
    GLuint vbo = 0;
    GLint  u_mvp = -1;
    GLint  u_color = -1;

    bool init();
    void draw(const glm::mat4& view_rot, const glm::mat4& proj,
              const glm::vec3& cam_pos, int bx, int by, int bz) const;
    void destroy();
};
