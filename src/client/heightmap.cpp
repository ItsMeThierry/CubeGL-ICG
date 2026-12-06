#include "heightmap.h"
#include "types.h"

#include <algorithm>
#include <vector>

Heightmap::~Heightmap() {
    destroy();
}

bool Heightmap::init(int chunk_radius) {
    destroy();

    const int needed = std::max(16, 2 * (chunk_radius + 2) + 1);
    int p2 = 16;
    while (p2 < needed) p2 *= 2;

    grid_chunks_ = p2;
    tex_size_    = grid_chunks_ * world_const::CHUNK_SIZE;

    std::vector<std::uint16_t> zeros((std::size_t)tex_size_ * (std::size_t)tex_size_, 0);

    glGenTextures(1, &tex_);
    glBindTexture(GL_TEXTURE_2D, tex_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R16UI,
                 tex_size_, tex_size_, 0,
                 GL_RED_INTEGER, GL_UNSIGNED_SHORT, zeros.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glBindTexture(GL_TEXTURE_2D, 0);

    return tex_ != 0;
}

void Heightmap::update(const HeightmapUpdate& up) {
    if (!tex_) return;
    const int S  = world_const::CHUNK_SIZE;
    const int tx = floor_mod((int)up.cx, grid_chunks_) * S;
    const int tz = floor_mod((int)up.cz, grid_chunks_) * S;

    glBindTexture(GL_TEXTURE_2D, tex_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
    glTexSubImage2D(GL_TEXTURE_2D, 0,
                    tx, tz, S, S,
                    GL_RED_INTEGER, GL_UNSIGNED_SHORT,
                    up.heights.data());
    glBindTexture(GL_TEXTURE_2D, 0);
}

void Heightmap::destroy() {
    if (tex_) {
        glDeleteTextures(1, &tex_);
        tex_ = 0;
    }
    grid_chunks_ = 0;
    tex_size_    = 0;
}
