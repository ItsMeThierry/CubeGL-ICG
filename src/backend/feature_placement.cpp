#include "feature_placement.h"

#include "caves.h"
#include "noise_field.h"

void apply_features_to_chunk(const FeaturePlacementContext& ctx) {
    if (!ctx.cfg.features_enabled || !ctx.local_cols) return;

    const int base_x = static_cast<int>(ctx.cp.x) * world_const::CHUNK_SIZE;
    const int base_y = static_cast<int>(ctx.cp.y) * world_const::CHUNK_SIZE;
    const int base_z = static_cast<int>(ctx.cp.z) * world_const::CHUNK_SIZE;

    const int chunk_x_end = base_x + world_const::CHUNK_SIZE;
    const int chunk_y_end = base_y + world_const::CHUNK_SIZE;
    const int chunk_z_end = base_z + world_const::CHUNK_SIZE;

    const int M = ctx.max_feature_reach_xz;

    for (int wz = base_z - M; wz < chunk_z_end + M; ++wz) {
        const bool in_z = (wz >= base_z && wz < chunk_z_end);
        for (int wx = base_x - M; wx < chunk_x_end + M; ++wx) {
            const bool in_x = (wx >= base_x && wx < chunk_x_end);
            const bool inside_chunk_xz = in_x && in_z;

            FeatureColumnInfo col;
            if (inside_chunk_xz) {
                col = ctx.local_cols[(wz - base_z) * world_const::CHUNK_SIZE + (wx - base_x)];
            } else if (ctx.lookup_column_outside) {
                col = ctx.lookup_column_outside(wx, wz);
            } else {
                continue;
            }

            if (!col.biome || col.biome->features.empty()) continue;

            const int y0 = col.height + 1;
            if (y0 >= world_const::WORLD_HEIGHT) continue;

            for (const Feature& f : col.biome->features) {
                // Descarta features que nao alcancam este chunk em XZ ou Y.
                if (wx + f.reach_xz < base_x || wx - f.reach_xz >= chunk_x_end ||
                    wz + f.reach_xz < base_z || wz - f.reach_xz >= chunk_z_end) {
                    continue;
                }
                if (y0 + f.reach_y_max < base_y || y0 + f.reach_y_min >= chunk_y_end) {
                    continue;
                }

                // Sorteio deterministico primeiro (barato e descarta a maioria).
                if (!feature_should_spawn_at(f, ctx.cfg.seed, wx, wz)) {
                    continue;
                }

                // Se o bloco de superficie onde a feature nasce foi escavado por
                // uma caverna, aborta em TODOS os chunks (inclusive nos vizinhos).
                CaveColumnInfo cave_hint{col.height, col.biome};
                if (is_cave_carved_at(ctx.noise, ctx.cfg, wx, col.height, wz, &cave_hint)) {
                    continue;
                }

                // Regras de colocacao (consultam apenas o terreno).
                if (f.medium == FeatureMedium::Ar) {
                    if (y0 <= ctx.cfg.sea_level) continue;
                } else { // Agua
                    if (y0 > ctx.cfg.sea_level) continue;
                    if ((ctx.cfg.sea_level - y0 + 1) < f.min_water_above) continue;
                }

                const BlockID surf = col.biome->surface_block;
                bool base_ok = false;
                for (BlockID allowed : f.base_blocks) {
                    if (allowed == surf) {
                        base_ok = true;
                        break;
                    }
                }
                if (!base_ok) continue;

                if (f.has_height_range &&
                    (col.height < f.height_min || col.height > f.height_max)) {
                    continue;
                }
                if (f.has_temp_range &&
                    (col.temperature < f.temp_min || col.temperature > f.temp_max)) {
                    continue;
                }
                if (f.has_eros_range &&
                    (col.erosion < f.eros_min || col.erosion > f.eros_max)) {
                    continue;
                }
                if (f.has_cont_range &&
                    (col.continentalness < f.cont_min || col.continentalness > f.cont_max)) {
                    continue;
                }
                if (f.free_sides && ctx.surface_height_at) {
                    if (ctx.surface_height_at(wx + 1, wz) > y0 ||
                        ctx.surface_height_at(wx - 1, wz) > y0 ||
                        ctx.surface_height_at(wx, wz + 1) > y0 ||
                        ctx.surface_height_at(wx, wz - 1) > y0) {
                        continue;
                    }
                }

                apply_feature_to_chunk(f, ctx.cfg.seed, wx, y0, wz,
                                       base_x, base_y, base_z, ctx.chunk);
            }
        }
    }
}