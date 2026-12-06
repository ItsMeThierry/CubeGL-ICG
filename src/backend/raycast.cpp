#include "raycast.h"

#include "blocks.h"
#include "messages.h"

#include <cmath>

RaycastHit raycast_dda(const World& world,
                       float ox, float oy, float oz,
                       float dx, float dy, float dz,
                       float max_dist) {
    RaycastHit res{};
    if (max_dist <= 0.0f) return res;

    const float len = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (len < 1e-6f) return res;
    dx /= len;
    dy /= len;
    dz /= len;

    int vx = (int)std::floor(ox);
    int vy = (int)std::floor(oy);
    int vz = (int)std::floor(oz);

    const BlockID agua_id = block_id_or("agua");

    // Origem ja dentro de um bloco selecionavel (noclip permite entrar em blocos).
    {
        BlockID start_id = world.get_block(vx, vy, vz);
        if (start_id != block_id::AR && start_id != agua_id) {
            res.hit = true;
            res.bx = vx;
            res.by = vy;
            res.bz = vz;
            res.face = -1;
            res.prev_x = vx;
            res.prev_y = vy;
            res.prev_z = vz;
            return res;
        }
    }

    static constexpr float INF = 1e30f;

    const int step_x = (dx > 0.0f) ? 1 : (dx < 0.0f ? -1 : 0);
    const int step_y = (dy > 0.0f) ? 1 : (dy < 0.0f ? -1 : 0);
    const int step_z = (dz > 0.0f) ? 1 : (dz < 0.0f ? -1 : 0);

    const float t_delta_x = (step_x != 0) ? std::abs(1.0f / dx) : INF;
    const float t_delta_y = (step_y != 0) ? std::abs(1.0f / dy) : INF;
    const float t_delta_z = (step_z != 0) ? std::abs(1.0f / dz) : INF;

    float t_max_x = INF;
    if (step_x > 0)      t_max_x = ((float)(vx + 1) - ox) / dx;
    else if (step_x < 0) t_max_x = (ox - (float)vx) / (-dx);

    float t_max_y = INF;
    if (step_y > 0)      t_max_y = ((float)(vy + 1) - oy) / dy;
    else if (step_y < 0) t_max_y = (oy - (float)vy) / (-dy);

    float t_max_z = INF;
    if (step_z > 0)      t_max_z = ((float)(vz + 1) - oz) / dz;
    else if (step_z < 0) t_max_z = (oz - (float)vz) / (-dz);

    float t = 0.0f;
    while (true) {
        const int prev_x = vx;
        const int prev_y = vy;
        const int prev_z = vz;
        int hit_face = -1;

        if (t_max_x <= t_max_y && t_max_x <= t_max_z) {
            t = t_max_x;
            t_max_x += t_delta_x;
            vx += step_x;
            hit_face = (step_x > 0) ? face_index::OESTE : face_index::LESTE;
        } else if (t_max_y <= t_max_z) {
            t = t_max_y;
            t_max_y += t_delta_y;
            vy += step_y;
            hit_face = (step_y > 0) ? face_index::BASE : face_index::TOPO;
        } else {
            t = t_max_z;
            t_max_z += t_delta_z;
            vz += step_z;
            hit_face = (step_z > 0) ? face_index::NORTE : face_index::SUL;
        }

        if (t > max_dist) break;

        const BlockID id = world.get_block(vx, vy, vz);
        if (id != block_id::AR && id != agua_id) {
            res.hit = true;
            res.bx = vx;
            res.by = vy;
            res.bz = vz;
            res.face = hit_face;
            res.prev_x = prev_x;
            res.prev_y = prev_y;
            res.prev_z = prev_z;
            return res;
        }
    }

    return res;
}
