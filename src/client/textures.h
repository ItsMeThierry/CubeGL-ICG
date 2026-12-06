#pragma once

#include <glad/glad.h>
#include <string>

// Cria uma GL_TEXTURE_2D_ARRAY a partir de um atlas PNG.
// `tile_size` = tamanho de cada tile (ex.: 16). O atlas deve ter
// largura/altura multiplas de tile_size.
// Retorna 0 em caso de erro.
GLuint texture_array_load_atlas(const std::string& path, int tile_size);

// Monta um unico GL_TEXTURE_2D_ARRAY a partir das texturas referenciadas pelos
// blocos registrados (sem duplicatas), usando a lista de `block_texture_layers()`.
// Se `save_debug_atlas` for true, grava `atlas_debug.png`.
// Retorna 0 em caso de erro.
GLuint texture_array_build_from_registry(int tile_size, bool save_debug_atlas = false);
