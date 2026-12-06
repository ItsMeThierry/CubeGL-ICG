#include "outline.h"
#include "shaders.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

bool BlockOutline::init() {
    program = shader_load("assets/shaders/outline.vert", "assets/shaders/outline.frag");
    if (!program) return false;

    u_mvp   = glGetUniformLocation(program, "u_mvp");
    u_color = glGetUniformLocation(program, "u_color");

    // Folga de 0.002 para evitar z-fighting com as faces do bloco.
    const float lo = -0.002f;
    const float hi =  1.002f;

    // 12 arestas do cubo (24 vertices).
    const float edges[] = {
        // Base (y = lo)
        lo, lo, lo,  hi, lo, lo,
        hi, lo, lo,  hi, lo, hi,
        hi, lo, hi,  lo, lo, hi,
        lo, lo, hi,  lo, lo, lo,
        // Topo (y = hi)
        lo, hi, lo,  hi, hi, lo,
        hi, hi, lo,  hi, hi, hi,
        hi, hi, hi,  lo, hi, hi,
        lo, hi, hi,  lo, hi, lo,
        // Colunas verticais
        lo, lo, lo,  lo, hi, lo,
        hi, lo, lo,  hi, hi, lo,
        hi, lo, hi,  hi, hi, hi,
        lo, lo, hi,  lo, hi, hi,
    };

    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(edges), edges, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void*)0);
    glBindVertexArray(0);

    return true;
}

void BlockOutline::draw(const glm::mat4& view_rot, const glm::mat4& proj,
                        const glm::vec3& cam_pos, int bx, int by, int bz) const {
    if (!program || !vao) return;

    const glm::vec3 rel((float)bx - cam_pos.x,
                        (float)by - cam_pos.y,
                        (float)bz - cam_pos.z);
    const glm::mat4 model = glm::translate(glm::mat4(1.0f), rel);
    const glm::mat4 mvp   = proj * view_rot * model;

    glUseProgram(program);
    glUniformMatrix4fv(u_mvp, 1, GL_FALSE, glm::value_ptr(mvp));
    glUniform4f(u_color, 0.0f, 0.0f, 0.0f, 0.75f);

    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    glBindVertexArray(vao);
    glDrawArrays(GL_LINES, 0, 24);
    glBindVertexArray(0);

    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    glUseProgram(0);
}

void BlockOutline::destroy() {
    if (vbo) glDeleteBuffers(1, &vbo);
    if (vao) glDeleteVertexArrays(1, &vao);
    if (program) shader_destroy(program);
    vbo = vao = program = 0;
    u_mvp = u_color = -1;
}
