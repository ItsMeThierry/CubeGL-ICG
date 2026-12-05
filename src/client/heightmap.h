#pragma once

#include "messages.h"

#include <glad/glad.h>

// Textura toroidal 2D (GL_R16UI) com a altura da superficie das colunas
// ao redor do jogador. Usada para escurecer cavernas/telhados (vis_sky) e
// como fallback da sombra do sol fora do shadow map (RF-14).
class Heightmap {
public:
    Heightmap() = default;
    ~Heightmap();

    Heightmap(const Heightmap&) = delete;
    Heightmap& operator=(const Heightmap&) = delete;

    bool init(int chunk_radius);
    void update(const HeightmapUpdate& up);
    void destroy();

    GLuint texture() const { return tex_; }
    int    size_texels() const { return tex_size_; }

private:
    GLuint tex_ = 0;
    int    grid_chunks_ = 0;
    int    tex_size_    = 0;
};
