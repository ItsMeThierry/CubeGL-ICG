#include "caves.h"

#include "noise_field.h"

#include <algorithm>
#include <cmath>

namespace {

// Converte coordenada inteira de mundo para indice de celula da grade de passo STEP (floor div)
// e fator fracionario t in [0, 1). Funciona corretamente para coordenadas negativas.
inline void grid_cell_and_frac(int w, int step, int& cell, float& t) {
    int rem = w % step;
    if (rem < 0) rem += step;
    cell = (w - rem) / step;
    t = static_cast<float>(rem) / static_cast<float>(step);
}

inline bool is_ocean_column(const CaveColumnInfo& col) {
    return col.biome != nullptr && col.biome->name == "oceano";
}

} // namespace

bool is_cave_carved_at(const NoiseField& noise,
                       const Config& cfg,
                       int wx,
                       int wy,
                       int wz,
                       const CaveColumnInfo* col_hint) {
    if (wy < 1) return false;

    CaveColumnInfo col_storage;
    const CaveColumnInfo* col = col_hint;
    if (!col) {
        col_storage.height = 1;
        col_storage.biome  = nullptr;
        col = &col_storage;
    }

    const int margin = is_ocean_column(*col) ? std::max(0, cfg.cave_surface_margin) : 0;
    if (col_hint != nullptr && wy > col->height - margin) return false;

    constexpr int STEP = world_const::CHUNK_SIZE / 4;

    int cx, cy, cz;
    float tx, ty, tz;
    grid_cell_and_frac(wx, STEP, cx, tx);
    grid_cell_and_frac(wy, STEP, cy, ty);
    grid_cell_and_frac(wz, STEP, cz, tz);

    const float x0 = static_cast<float>(cx * STEP);
    const float x1 = static_cast<float>((cx + 1) * STEP);
    const float y0 = static_cast<float>(cy * STEP);
    const float y1 = static_cast<float>((cy + 1) * STEP);
    const float z0 = static_cast<float>(cz * STEP);
    const float z1 = static_cast<float>((cz + 1) * STEP);

    const float n_large = NoiseField::trilerp(
        noise.sample_caves_large(x0, y0, z0),
        noise.sample_caves_large(x1, y0, z0),
        noise.sample_caves_large(x0, y1, z0),
        noise.sample_caves_large(x1, y1, z0),
        noise.sample_caves_large(x0, y0, z1),
        noise.sample_caves_large(x1, y0, z1),
        noise.sample_caves_large(x0, y1, z1),
        noise.sample_caves_large(x1, y1, z1),
        tx, ty, tz
    );

    if (n_large > cfg.noise.caves_large.threshold) {
        return true;
    }

    const float tunnel_eps = cfg.noise.tunnels.epsilon;
    if (tunnel_eps > 0.0f) {
        const float n_ta = NoiseField::trilerp(
            noise.sample_tunnel_a(x0, y0, z0),
            noise.sample_tunnel_a(x1, y0, z0),
            noise.sample_tunnel_a(x0, y1, z0),
            noise.sample_tunnel_a(x1, y1, z0),
            noise.sample_tunnel_a(x0, y0, z1),
            noise.sample_tunnel_a(x1, y0, z1),
            noise.sample_tunnel_a(x0, y1, z1),
            noise.sample_tunnel_a(x1, y1, z1),
            tx, ty, tz
        );
        const float n_tb = NoiseField::trilerp(
            noise.sample_tunnel_b(x0, y0, z0),
            noise.sample_tunnel_b(x1, y0, z0),
            noise.sample_tunnel_b(x0, y1, z0),
            noise.sample_tunnel_b(x1, y1, z0),
            noise.sample_tunnel_b(x0, y0, z1),
            noise.sample_tunnel_b(x1, y0, z1),
            noise.sample_tunnel_b(x0, y1, z1),
            noise.sample_tunnel_b(x1, y1, z1),
            tx, ty, tz
        );

        if (std::fabs(n_ta) < tunnel_eps && std::fabs(n_tb) < tunnel_eps) {
            return true;
        }
    }

    return false;
}

void carve_caves_in_chunk(const NoiseField& noise,
                          const Config& cfg,
                          const ChunkPos& cp,
                          const CaveColumnInfo* local_cols,
                          Chunk& chunk) {
    constexpr int STEP   = world_const::CHUNK_SIZE / 4;
    constexpr int GRID_N = (world_const::CHUNK_SIZE / STEP) + 1;

    const int base_x = static_cast<int>(cp.x) * world_const::CHUNK_SIZE;
    const int base_y = static_cast<int>(cp.y) * world_const::CHUNK_SIZE;
    const int base_z = static_cast<int>(cp.z) * world_const::CHUNK_SIZE;

    const int margin        = std::max(0, cfg.cave_surface_margin);
    const float cave_thresh = cfg.noise.caves_large.threshold;
    const float tunnel_eps  = cfg.noise.tunnels.epsilon;

    if (base_y + world_const::CHUNK_SIZE - 1 < 1) return;

    int max_possible_y = 1;
    for (int i = 0; i < world_const::CHUNK_SIZE * world_const::CHUNK_SIZE; ++i) {
        const int col_max_y = local_cols[i].height - (is_ocean_column(local_cols[i]) ? margin : 0);
        if (col_max_y > max_possible_y) {
            max_possible_y = col_max_y;
        }
    }
    if (base_y > max_possible_y) return;

    float grid_large[GRID_N * GRID_N * GRID_N];
    float grid_tun_a[GRID_N * GRID_N * GRID_N];
    float grid_tun_b[GRID_N * GRID_N * GRID_N];

    auto gidx = [&](int gx, int gy, int gz) -> int {
        return (gz * GRID_N + gy) * GRID_N + gx;
    };

    for (int gz = 0; gz < GRID_N; ++gz) {
        const float wz = static_cast<float>(base_z + gz * STEP);
        for (int gy = 0; gy < GRID_N; ++gy) {
            const float wy = static_cast<float>(base_y + gy * STEP);
            for (int gx = 0; gx < GRID_N; ++gx) {
                const float wx = static_cast<float>(base_x + gx * STEP);
                const int idx = gidx(gx, gy, gz);
                grid_large[idx] = noise.sample_caves_large(wx, wy, wz);
                grid_tun_a[idx] = noise.sample_tunnel_a(wx, wy, wz);
                grid_tun_b[idx] = noise.sample_tunnel_b(wx, wy, wz);
            }
        }
    }

    const BlockID air_id   = block_id::AR;
    const BlockID water_id = block_id_or("agua");
    const BlockID ice_id   = block_id_or("gelo");

    for (int cz = 0; cz < GRID_N - 1; ++cz) {
        for (int cy = 0; cy < GRID_N - 1; ++cy) {
            for (int cx = 0; cx < GRID_N - 1; ++cx) {
                const float l000 = grid_large[gidx(cx,     cy,     cz    )];
                const float l100 = grid_large[gidx(cx + 1, cy,     cz    )];
                const float l010 = grid_large[gidx(cx,     cy + 1, cz    )];
                const float l110 = grid_large[gidx(cx + 1, cy + 1, cz    )];
                const float l001 = grid_large[gidx(cx,     cy,     cz + 1)];
                const float l101 = grid_large[gidx(cx + 1, cy,     cz + 1)];
                const float l011 = grid_large[gidx(cx,     cy + 1, cz + 1)];
                const float l111 = grid_large[gidx(cx + 1, cy + 1, cz + 1)];

                const float a000 = grid_tun_a[gidx(cx,     cy,     cz    )];
                const float a100 = grid_tun_a[gidx(cx + 1, cy,     cz    )];
                const float a010 = grid_tun_a[gidx(cx,     cy + 1, cz    )];
                const float a110 = grid_tun_a[gidx(cx + 1, cy + 1, cz    )];
                const float a001 = grid_tun_a[gidx(cx,     cy,     cz + 1)];
                const float a101 = grid_tun_a[gidx(cx + 1, cy,     cz + 1)];
                const float a011 = grid_tun_a[gidx(cx,     cy + 1, cz + 1)];
                const float a111 = grid_tun_a[gidx(cx + 1, cy + 1, cz + 1)];

                const float b000 = grid_tun_b[gidx(cx,     cy,     cz    )];
                const float b100 = grid_tun_b[gidx(cx + 1, cy,     cz    )];
                const float b010 = grid_tun_b[gidx(cx,     cy + 1, cz    )];
                const float b110 = grid_tun_b[gidx(cx + 1, cy + 1, cz    )];
                const float b001 = grid_tun_b[gidx(cx,     cy,     cz + 1)];
                const float b101 = grid_tun_b[gidx(cx + 1, cy,     cz + 1)];
                const float b011 = grid_tun_b[gidx(cx,     cy + 1, cz + 1)];
                const float b111 = grid_tun_b[gidx(cx + 1, cy + 1, cz + 1)];

                for (int dz = 0; dz < STEP; ++dz) {
                    const int lz = cz * STEP + dz;
                    const float tz = static_cast<float>(dz) / static_cast<float>(STEP);

                    for (int dy = 0; dy < STEP; ++dy) {
                        const int ly = cy * STEP + dy;
                        const int wy = base_y + ly;
                        if (wy < 1) continue;
                        const float ty = static_cast<float>(dy) / static_cast<float>(STEP);

                        for (int dx = 0; dx < STEP; ++dx) {
                            const int lx = cx * STEP + dx;
                            const int col_idx = lz * world_const::CHUNK_SIZE + lx;
                            const CaveColumnInfo& col = local_cols[col_idx];
                            const bool ocean = is_ocean_column(col);
                            const int max_carve_y = col.height - (ocean ? margin : 0);
                            if (wy > max_carve_y) continue;

                            const BlockID cur = chunk.get(lx, ly, lz);
                            if (cur == air_id || cur == water_id || cur == ice_id) {
                                continue;
                            }

                            const float tx = static_cast<float>(dx) / static_cast<float>(STEP);
                            const float n_large = NoiseField::trilerp(l000, l100, l010, l110,
                                                                      l001, l101, l011, l111,
                                                                      tx, ty, tz);
                            bool carve = (n_large > cave_thresh);

                            if (!carve && tunnel_eps > 0.0f) {
                                const float n_ta = NoiseField::trilerp(a000, a100, a010, a110,
                                                                       a001, a101, a011, a111,
                                                                       tx, ty, tz);
                                const float n_tb = NoiseField::trilerp(b000, b100, b010, b110,
                                                                       b001, b101, b011, b111,
                                                                       tx, ty, tz);
                                if (std::fabs(n_ta) < tunnel_eps &&
                                    std::fabs(n_tb) < tunnel_eps) {
                                    carve = true;
                                }
                            }

                            if (carve) {
                                chunk.set(lx, ly, lz, air_id);

                                if (!ocean && (ly + 1) < world_const::CHUNK_SIZE) {
                                    const BlockID above = chunk.get(lx, ly + 1, lz);
                                    if (above == water_id || above == ice_id) {
                                        chunk.set(lx, ly + 1, lz, air_id);
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}