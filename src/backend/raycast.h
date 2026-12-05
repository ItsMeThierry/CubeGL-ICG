#pragma once

#include "world.h"

// Resultado do raycast DDA (secao 4.6).
// (bx, by, bz) = voxel atingido.
// face         = indice da face atingida (face_index::*), ou -1 se a origem
//                ja estiver dentro de um bloco solido.
// (prev_x, prev_y, prev_z) = voxel livre imediatamente anterior (onde colocar).
struct RaycastHit {
    bool hit = false;
    int  bx = 0, by = 0, bz = 0;
    int  face = -1;
    int  prev_x = 0, prev_y = 0, prev_z = 0;
};

// Algoritmo DDA 3D (Amanatides & Woo) em grade de voxels unitarios.
// Ignora Ar e Agua (secao 4.6).
RaycastHit raycast_dda(const World& world,
                       float ox, float oy, float oz,
                       float dx, float dy, float dz,
                       float max_dist);
