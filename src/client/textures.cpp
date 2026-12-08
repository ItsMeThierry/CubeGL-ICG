#include "textures.h"
#include "blocks.h"

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#include <cstdio>
#include <cstring>
#include <vector>

GLuint texture_array_build_from_registry(int tile_size, bool save_debug_atlas) {
    const auto& layers = block_texture_layers();
    if (layers.empty() || tile_size <= 0) {
        std::fprintf(stderr, "[texture] nenhuma textura registrada para montar o atlas\n");
        return 0;
    }

    const int layer_count = (int)layers.size();
    const size_t layer_bytes = (size_t)tile_size * (size_t)tile_size * 4;
    std::vector<unsigned char> all((size_t)layer_count * layer_bytes, 0);

    stbi_set_flip_vertically_on_load(1);
    for (int i = 0; i < layer_count; ++i) {
        int w = 0, h = 0, ch = 0;
        unsigned char* data = stbi_load(layers[i].fullPath.c_str(), &w, &h, &ch, 4);
        if (!data) {
            std::fprintf(stderr, "[texture] falha ao carregar '%s'\n",
                         layers[i].fullPath.c_str());
            return 0;
        }
        if (w != tile_size || h != tile_size) {
            std::fprintf(stderr, "[texture] '%s' tem tamanho %dx%d (esperado %dx%d)\n",
                         layers[i].fullPath.c_str(), w, h, tile_size, tile_size);
            stbi_image_free(data);
            return 0;
        }
        std::memcpy(all.data() + (size_t)i * layer_bytes, data, layer_bytes);
        stbi_image_free(data);
    }

    if (save_debug_atlas) {
        const int dbg_w = layer_count * tile_size;
        const int dbg_h = tile_size;
        std::vector<unsigned char> dbg((size_t)dbg_w * dbg_h * 4, 0);
        for (int i = 0; i < layer_count; ++i) {
            const unsigned char* src_layer = all.data() + (size_t)i * layer_bytes;
            for (int y = 0; y < tile_size; ++y) {
                // Desfaz o flip vertical para gravar o PNG na orientacao normal.
                const int src_y = tile_size - 1 - y;
                const unsigned char* src_row = src_layer + (size_t)src_y * tile_size * 4;
                unsigned char* dst_row = dbg.data() + ((size_t)y * dbg_w + (size_t)i * tile_size) * 4;
                std::memcpy(dst_row, src_row, (size_t)tile_size * 4);
            }
        }
        if (stbi_write_png("atlas_debug.png", dbg_w, dbg_h, 4, dbg.data(), dbg_w * 4)) {
            std::fprintf(stderr, "[texture] atlas_debug.png salvo (%dx%d, %d camadas)\n",
                         dbg_w, dbg_h, layer_count);
        } else {
            std::fprintf(stderr, "[texture] aviso: falha ao salvar atlas_debug.png\n");
        }
    }

    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D_ARRAY, tex);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8,
                 tile_size, tile_size, layer_count,
                 0, GL_RGBA, GL_UNSIGNED_BYTE, all.data());

    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glGenerateMipmap(GL_TEXTURE_2D_ARRAY);

    glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
    return tex;
}
