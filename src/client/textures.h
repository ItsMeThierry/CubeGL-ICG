#pragma once

#include <glad/glad.h>
#include <string>

// Monta um unico GL_TEXTURE_2D_ARRAY a partir das texturas referenciadas pelos
// blocos registrados (sem duplicatas), usando a lista de `block_texture_layers()`.
// Se `save_debug_atlas` for true, grava `atlas_debug.png`.
// Retorna 0 em caso de erro.
GLuint texture_array_build_from_registry(int tile_size, bool save_debug_atlas = false);
