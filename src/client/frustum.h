#pragma once

#include <glm/glm.hpp>

// Extrai os 6 planos de frustum de vp = proj * view (Gribb-Hartmann).
// Planos em ordem: esquerda, direita, baixo, cima, perto, longe.
// Cada plano em vec4 (a,b,c,d), com a*x+b*y+c*z+d >= 0 = "dentro".
struct Frustum {
    glm::vec4 p[6];
};

inline Frustum extract_frustum(const glm::mat4& vp) {
    Frustum f;
    // Linhas da matriz vp (glm e column-major: vp[c][r] = linha r, coluna c).
    glm::vec4 r0(vp[0][0], vp[1][0], vp[2][0], vp[3][0]);
    glm::vec4 r1(vp[0][1], vp[1][1], vp[2][1], vp[3][1]);
    glm::vec4 r2(vp[0][2], vp[1][2], vp[2][2], vp[3][2]);
    glm::vec4 r3(vp[0][3], vp[1][3], vp[2][3], vp[3][3]);
    f.p[0] = r3 + r0; // esquerda
    f.p[1] = r3 - r0; // direita
    f.p[2] = r3 + r1; // baixo
    f.p[3] = r3 - r1; // cima
    f.p[4] = r3 + r2; // perto
    f.p[5] = r3 - r2; // longe
    for (int i = 0; i < 6; ++i) {
        float len = glm::length(glm::vec3(f.p[i]));
        if (len > 0.0f) f.p[i] /= len;
    }
    return f;
}

// Testa um AABB (em coordenadas de mundo ou relativas) contra o frustum.
inline bool aabb_in_frustum(const Frustum& f,
                            const glm::vec3& mn, const glm::vec3& mx) {
    for (int i = 0; i < 6; ++i) {
        const glm::vec4& p = f.p[i];
        // Canto "positivo" do AABB em relacao ao plano (o mais distante).
        glm::vec3 pos(
            p.x >= 0.0f ? mx.x : mn.x,
            p.y >= 0.0f ? mx.y : mn.y,
            p.z >= 0.0f ? mx.z : mn.z);
        if (p.x * pos.x + p.y * pos.y + p.z * pos.z + p.w < 0.0f)
            return false;
    }
    return true;
}
