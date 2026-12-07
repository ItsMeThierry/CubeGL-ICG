// Unico ponto do projeto que define a implementacao do FastNoiseLite.
// Sem isso, o linker reclama de simbolos indefinidos.
#define FNL_IMPL
#include "FastNoiseLite.h"

#include "generator.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>

namespace {

// Deriva uma seed estavel para um mapa a partir da seed do mundo.
// (FNV-1a de 32 bits aplicado sobre a seed + constante do mapa.)
std::uint32_t derive_seed(std::uint32_t base, std::uint32_t salt) {
    std::uint32_t h = base ^ salt;
    h ^= h >> 16;
    h *= 0x7feb352dU;
    h ^= h >> 15;
    h *= 0x846ca68bU;
    h ^= h >> 16;
    return h;
}

// FastNoiseLite nao e const nos getters de configuracao, entao guardamos os
// ponteiros como unique_ptr e expomos versoes const via const_cast aqui.
// (A chamada GetNoise() e thread-safe apos configuracao, segundo o README.)
float sample_noise_2d(const FastNoiseLite& n, float x, float y) {
    return const_cast<FastNoiseLite&>(n).GetNoise(x, y);
}

float sample_noise_3d(const FastNoiseLite& n, float x, float y, float z) {
    return const_cast<FastNoiseLite&>(n).GetNoise(x, y, z);
}

inline float lerp1d(float a, float b, float t) {
    return a + t * (b - a);
}

float trilerp(float c000, float c100, float c010, float c110,
              float c001, float c101, float c011, float c111,
              float tx, float ty, float tz) {
    const float c00 = lerp1d(c000, c100, tx);
    const float c10 = lerp1d(c010, c110, tx);
    const float c01 = lerp1d(c001, c101, tx);
    const float c11 = lerp1d(c011, c111, tx);

    const float c0 = lerp1d(c00, c10, ty);
    const float c1 = lerp1d(c01, c11, ty);

    return lerp1d(c0, c1, tz);
}

// Configura uma instancia com frequencia/oitavas do config.
void configure_noise(FastNoiseLite& n, std::uint32_t seed,
                     float freq, int octaves) {
    n.SetSeed((int)seed);
    n.SetNoiseType(FastNoiseLite::NoiseType_Perlin);
    n.SetFrequency(freq);
    n.SetFractalType(FastNoiseLite::FractalType_FBm);
    n.SetFractalOctaves(octaves);
    // Lacunaridade e ganho padrao do FBM do FastNoiseLite ja sao razoaveis.
}

float clamp_unit(float v) {
    if (v < -1.0f) return -1.0f;
    if (v >  1.0f) return  1.0f;
    return v;
}

void read_range(const nlohmann::json& j, const char* key, BiomeRange& out) {
    if (!j.contains(key)) return; // faixa omitida aceita qualquer valor
    const auto& r = j[key];
    if (!r.is_object()) {
        std::fprintf(stderr, "[biomas] '%s' deveria ser objeto {min, max}\n", key);
        return;
    }
    if (r.contains("min") && r["min"].is_number()) out.min = r["min"].get<float>();
    if (r.contains("max") && r["max"].is_number()) out.max = r["max"].get<float>();
}

bool parse_biome_file(const std::filesystem::path& path, Biome& out) {
    std::ifstream f(path);
    if (!f) {
        std::fprintf(stderr, "[biomas] nao foi possivel abrir '%s'\n",
                     path.string().c_str());
        return false;
    }

    nlohmann::json j;
    try {
        f >> j;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "[biomas] JSON invalido em '%s': %s\n",
                     path.string().c_str(), e.what());
        return false;
    }

    if (!j.is_object()) {
        std::fprintf(stderr, "[biomas] '%s' deveria conter um objeto JSON\n",
                     path.string().c_str());
        return false;
    }

    out = Biome{};
    out.name = path.stem().string();
    if (j.contains("nome") && j["nome"].is_string()) {
        out.name = j["nome"].get<std::string>();
    }
    if (j.contains("prioridade") && j["prioridade"].is_number_integer()) {
        out.priority = j["prioridade"].get<int>();
    }

    read_range(j, "temperatura",      out.temperature);
    read_range(j, "erosao",           out.erosion);
    read_range(j, "continentalidade", out.continentalness);

    const std::string path_str = path.string();
    auto read_block = [&](const char* key, BlockID& dst) {
        if (!j.contains(key)) return;
        if (!j[key].is_string()) {
            std::fprintf(stderr, "[biomas] '%s' (campo '%s'): deveria ser nome interno do bloco (string)\n",
                         path_str.c_str(), key);
            return;
        }
        const std::string bname = j[key].get<std::string>();
        BlockID id = block_id::AR;
        if (!block_find_id(bname, id)) {
            std::fprintf(stderr, "[biomas] '%s' (campo '%s'): bloco '%s' nao existe\n",
                         path_str.c_str(), key, bname.c_str());
            return;
        }
        dst = id;
    };

    read_block("bloco_superficie", out.surface_block);
    read_block("bloco_subsolo",    out.subsurface_block);

    if (j.contains("profundidade_subsolo") &&
        j["profundidade_subsolo"].is_number_integer()) {
        out.subsurface_depth = std::max(0, j["profundidade_subsolo"].get<int>());
    }

    if (j.contains("pasta_features")) {
        const auto& pf = j["pasta_features"];
        if (pf.is_string()) {
            out.feature_dirs.push_back(pf.get<std::string>());
        } else if (pf.is_array()) {
            for (const auto& item : pf) {
                if (item.is_string()) {
                    out.feature_dirs.push_back(item.get<std::string>());
                } else {
                    std::fprintf(stderr,
                        "[biomas] '%s' (campo 'pasta_features'): itens devem ser strings\n",
                        path_str.c_str());
                }
            }
        } else {
            std::fprintf(stderr,
                "[biomas] '%s' (campo 'pasta_features'): deveria ser string ou lista de strings\n",
                path_str.c_str());
        }
    }

    if (j.contains("congela_agua")) {
        if (j["congela_agua"].is_boolean()) {
            out.freezes_water = j["congela_agua"].get<bool>();
        } else {
            std::fprintf(stderr,
                "[biomas] '%s' (campo 'congela_agua'): deveria ser booleano\n",
                path.string().c_str());
        }
    }

    return true;
}

// Converte coordenada inteira de mundo para indice de celula da grade de passo STEP (floor div)
// e fator fracionario t in [0, 1). Funciona corretamente para coordenadas negativas.
inline void grid_cell_and_frac(int w, int step, int& cell, float& t) {
    int rem = w % step;
    if (rem < 0) rem += step;
    cell = (w - rem) / step;
    t = static_cast<float>(rem) / static_cast<float>(step);
}

} // namespace

Generator::Generator() = default;
Generator::~Generator() = default;

void Generator::init(const Config& cfg, const char* biomes_dir) {
    cfg_ = cfg;

    noise_cont_ = std::make_unique<FastNoiseLite>();
    noise_eros_ = std::make_unique<FastNoiseLite>();
    noise_temp_ = std::make_unique<FastNoiseLite>();
    noise_rel_  = std::make_unique<FastNoiseLite>();
    noise_caves_large_ = std::make_unique<FastNoiseLite>();
    noise_tunnel_a_    = std::make_unique<FastNoiseLite>();
    noise_tunnel_b_    = std::make_unique<FastNoiseLite>();

    const auto& R = cfg_.noise;
    configure_noise(*noise_cont_,
                    derive_seed(cfg_.seed, 0x9E3779B9u),
                    R.continental.frequency, R.continental.octaves);
    configure_noise(*noise_eros_,
                    derive_seed(cfg_.seed, 0x85EBCA6Bu),
                    R.erosion.frequency, R.erosion.octaves);
    configure_noise(*noise_temp_,
                    derive_seed(cfg_.seed, 0xC2B2AE35u),
                    R.temperature.frequency, R.temperature.octaves);
    configure_noise(*noise_rel_,
                    derive_seed(cfg_.seed, 0x27D4EB2Fu),
                    R.relief.frequency, R.relief.octaves);
    configure_noise(*noise_caves_large_,
                    derive_seed(cfg_.seed, 0x517CC1B7u),
                    R.caves_large.frequency, R.caves_large.octaves);
    configure_noise(*noise_tunnel_a_,
                    derive_seed(cfg_.seed, 0x2C1B3C6Du),
                    R.tunnels.frequency, R.tunnels.octaves);
    configure_noise(*noise_tunnel_b_,
                    derive_seed(cfg_.seed, 0x297A2D39u),
                    R.tunnels.frequency, R.tunnels.octaves);

    load_biomes(biomes_dir);
}

void Generator::load_biomes(const char* biomes_dir) {
    biomes_.clear();
    fallback_biome_ = Biome{};
    max_feature_reach_xz_ = 0;

    if (!biomes_dir) return;

    std::error_code ec;
    if (!std::filesystem::exists(biomes_dir, ec) ||
        !std::filesystem::is_directory(biomes_dir, ec)) {
        std::fprintf(stderr,
            "[biomas] diretorio '%s' nao encontrado; usando bioma padrao.\n",
            biomes_dir);
        return;
    }

    // Coleta e ordena os caminhos para determinismo de carregamento em empate.
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(biomes_dir, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        if (entry.path().extension() == ".json") {
            files.push_back(entry.path());
        }
    }
    std::sort(files.begin(), files.end());

    for (const auto& path : files) {
        Biome b;
        if (parse_biome_file(path, b)) {
            if (!b.feature_dirs.empty()) {
                int biome_reach = 0;
                load_features_from_dirs(b.feature_dirs, b.name, b.features, biome_reach);
                max_feature_reach_xz_ = std::max(max_feature_reach_xz_, biome_reach);
            }
            biomes_.push_back(std::move(b));
        }
    }

    // Ordena por prioridade decrescente; o primeiro que casar vence.
    std::stable_sort(biomes_.begin(), biomes_.end(),
        [](const Biome& a, const Biome& b) {
            return a.priority > b.priority;
        });

    if (biomes_.empty()) {
        std::fprintf(stderr,
            "[biomas] nenhum bioma valido em '%s'; usando bioma padrao.\n",
            biomes_dir);
    } else {
        // Fallback usa o bioma de menor prioridade (ultimo apos sort).
        fallback_biome_ = biomes_.back();
    }
}

const Biome& Generator::select_biome(float cont, float eros, float temp) const {
    const float c = clamp_unit(cont);
    const float e = clamp_unit(eros);
    const float t = clamp_unit(temp);

    for (const auto& b : biomes_) {
        if (b.continentalness.contains(c) &&
            b.erosion.contains(e) &&
            b.temperature.contains(t)) {
            return b;
        }
    }
    return fallback_biome_;
}

// --- Amostragem de ruido (coordenadas de mundo) ---

float Generator::sample_continentalidade(float wx, float wz) const {
    return sample_noise_2d(*noise_cont_, wx, wz);
}
float Generator::sample_erosao(float wx, float wz) const {
    return sample_noise_2d(*noise_eros_, wx, wz);
}
float Generator::sample_temperatura(float wx, float wz) const {
    return sample_noise_2d(*noise_temp_, wx, wz);
}
float Generator::sample_relevo(float wx, float wz) const {
    return sample_noise_2d(*noise_rel_, wx, wz);
}

// --- Curvas ---

float Generator::eval_curve(const std::vector<std::pair<float, float>>& c,
                            float x) {
    if (c.empty()) return 0.0f;
    if (c.size() == 1) return c[0].second;
    if (x <= c.front().first) return c.front().second;
    if (x >= c.back().first)  return c.back().second;

    // Busca linear (curvas sao curtas: 3-5 pontos).
    for (std::size_t i = 0; i + 1 < c.size(); ++i) {
        float x0 = c[i].first,     y0 = c[i].second;
        float x1 = c[i + 1].first, y1 = c[i + 1].second;
        if (x >= x0 && x <= x1) {
            if (x1 == x0) return y0;
            float t = (x - x0) / (x1 - x0);
            return y0 + t * (y1 - y0);
        }
    }
    return c.back().second;
}

// --- Altura, bioma e caverna ---

int Generator::compute_height_from_samples(float cont, float eros, float rel) const {
    float base = eval_curve(cfg_.curve_continentalidade, cont);
    float amp  = eval_curve(cfg_.curve_erosao, eros);
    // O relevo varia em [-1, 1]; a amplitude ja e a altura maxima em blocos.
    float h = base + amp * rel;

    int hi = (int)std::lround(h);
    if (hi < 1) hi = 1;
    if (hi > world_const::WORLD_HEIGHT - 2)
        hi = world_const::WORLD_HEIGHT - 2;
    return hi;
}

int Generator::compute_height(int wx, int wz) const {
    float cont = sample_continentalidade((float)wx, (float)wz);
    float eros = sample_erosao((float)wx, (float)wz);
    float rel  = sample_relevo((float)wx, (float)wz);
    return compute_height_from_samples(cont, eros, rel);
}

int Generator::surface_height_at(int wx, int wz) const {
    return compute_height(wx, wz);
}

Generator::BiomeSample Generator::biome_sample_at(int wx, int wz) const {
    float cont = sample_continentalidade((float)wx, (float)wz);
    float eros = sample_erosao((float)wx, (float)wz);
    float temp = sample_temperatura((float)wx, (float)wz);
    BiomeSample out;
    out.name            = select_biome(cont, eros, temp).name.c_str();
    out.temperature     = temp;
    out.erosion         = eros;
    out.continentalness = cont;
    return out;
}

const char* Generator::biome_name_at(int wx, int wz) const {
    return biome_sample_at(wx, wz).name;
}

Generator::ColumnInfo Generator::column_info_at(int wx, int wz) const {
    const float cont = sample_continentalidade((float)wx, (float)wz);
    const float eros = sample_erosao((float)wx, (float)wz);
    const float temp = sample_temperatura((float)wx, (float)wz);
    const float rel  = sample_relevo((float)wx, (float)wz);

    ColumnInfo info;
    info.height          = compute_height_from_samples(cont, eros, rel);
    info.biome           = &select_biome(cont, eros, temp);
    info.temperature     = clamp_unit(temp);
    info.erosion         = clamp_unit(eros);
    info.continentalness = clamp_unit(cont);
    return info;
}

// Avalia exatamente o mesmo campo de caverna usado em carve_caves,
// mas em um ponto arbitrario (wx, wy, wz) — inclusive fora do chunk.
bool Generator::is_carved_at(int wx, int wy, int wz) const {
    if (wy < 1) return false;

    constexpr int STEP = world_const::CHUNK_SIZE / 4; // 4 blocos (mesmo passo de carve_caves)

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

    const float n_large = trilerp(
        sample_noise_3d(*noise_caves_large_, x0, y0, z0),
        sample_noise_3d(*noise_caves_large_, x1, y0, z0),
        sample_noise_3d(*noise_caves_large_, x0, y1, z0),
        sample_noise_3d(*noise_caves_large_, x1, y1, z0),
        sample_noise_3d(*noise_caves_large_, x0, y0, z1),
        sample_noise_3d(*noise_caves_large_, x1, y0, z1),
        sample_noise_3d(*noise_caves_large_, x0, y1, z1),
        sample_noise_3d(*noise_caves_large_, x1, y1, z1),
        tx, ty, tz
    );

    if (n_large > cfg_.noise.caves_large.threshold) {
        return true;
    }

    const float tunnel_eps = cfg_.noise.tunnels.epsilon;
    if (tunnel_eps > 0.0f) {
        const float n_ta = trilerp(
            sample_noise_3d(*noise_tunnel_a_, x0, y0, z0),
            sample_noise_3d(*noise_tunnel_a_, x1, y0, z0),
            sample_noise_3d(*noise_tunnel_a_, x0, y1, z0),
            sample_noise_3d(*noise_tunnel_a_, x1, y1, z0),
            sample_noise_3d(*noise_tunnel_a_, x0, y0, z1),
            sample_noise_3d(*noise_tunnel_a_, x1, y0, z1),
            sample_noise_3d(*noise_tunnel_a_, x0, y1, z1),
            sample_noise_3d(*noise_tunnel_a_, x1, y1, z1),
            tx, ty, tz
        );
        const float n_tb = trilerp(
            sample_noise_3d(*noise_tunnel_b_, x0, y0, z0),
            sample_noise_3d(*noise_tunnel_b_, x1, y0, z0),
            sample_noise_3d(*noise_tunnel_b_, x0, y1, z0),
            sample_noise_3d(*noise_tunnel_b_, x1, y1, z0),
            sample_noise_3d(*noise_tunnel_b_, x0, y0, z1),
            sample_noise_3d(*noise_tunnel_b_, x1, y0, z1),
            sample_noise_3d(*noise_tunnel_b_, x0, y1, z1),
            sample_noise_3d(*noise_tunnel_b_, x1, y1, z1),
            tx, ty, tz
        );

        if (std::fabs(n_ta) < tunnel_eps && std::fabs(n_tb) < tunnel_eps) {
            return true;
        }
    }

    return false;
}

void Generator::carve_caves(const ChunkPos& cp,
                            const ColumnInfo* local_cols,
                            Chunk& chunk) const {
    constexpr int STEP = world_const::CHUNK_SIZE / 4; // 8 celulas de 4x4x4
    constexpr int GRID_N = (world_const::CHUNK_SIZE / STEP) + 1; // 9 nos

    const int base_x = static_cast<int>(cp.x) * world_const::CHUNK_SIZE;
    const int base_y = static_cast<int>(cp.y) * world_const::CHUNK_SIZE;
    const int base_z = static_cast<int>(cp.z) * world_const::CHUNK_SIZE;

    const float cave_thresh = cfg_.noise.caves_large.threshold;
    const float tunnel_eps  = cfg_.noise.tunnels.epsilon;

    if (base_y + world_const::CHUNK_SIZE - 1 < 1) return;

    // O teto maximo possivel e a propria altura da superficie.
    int max_col_h = 1;
    for (int i = 0; i < world_const::CHUNK_SIZE * world_const::CHUNK_SIZE; ++i) {
        if (local_cols[i].height > max_col_h) {
            max_col_h = local_cols[i].height;
        }
    }
    if (base_y > max_col_h) return;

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
                grid_large[idx] = sample_noise_3d(*noise_caves_large_, wx, wy, wz);
                grid_tun_a[idx] = sample_noise_3d(*noise_tunnel_a_,    wx, wy, wz);
                grid_tun_b[idx] = sample_noise_3d(*noise_tunnel_b_,    wx, wy, wz);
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

                            // Permite escavar ate o bloco de superficie inclusive.
                            if (wy > local_cols[col_idx].height) continue;

                            // Ignora ar, agua (e gelo) para nao desperdiçar ruido nem apagar liquidos.
                            const BlockID cur = chunk.get(lx, ly, lz);
                            if (cur == air_id || cur == water_id || cur == ice_id) {
                                continue;
                            }

                            const float tx = static_cast<float>(dx) / static_cast<float>(STEP);
                            const float n_large = trilerp(l000, l100, l010, l110,
                                                          l001, l101, l011, l111,
                                                          tx, ty, tz);
                            bool carve = (n_large > cave_thresh);

                            if (!carve && tunnel_eps > 0.0f) {
                                const float n_ta = trilerp(a000, a100, a010, a110,
                                                           a001, a101, a011, a111,
                                                           tx, ty, tz);
                                const float n_tb = trilerp(b000, b100, b010, b110,
                                                           b001, b101, b011, b111,
                                                           tx, ty, tz);
                                if (std::fabs(n_ta) < tunnel_eps &&
                                    std::fabs(n_tb) < tunnel_eps) {
                                    carve = true;
                                }
                            }

                            if (carve) {
                                chunk.set(lx, ly, lz, air_id);
                            }
                        }
                    }
                }
            }
        }
    }
}

// --- Geracao de chunk ---

void Generator::generate_chunk(const ChunkPos& cp, Chunk& chunk) const {
    // Coordenadas de mundo da base do chunk.
    const int base_x = (int)cp.x * world_const::CHUNK_SIZE;
    const int base_y = (int)cp.y * world_const::CHUNK_SIZE;
    const int base_z = (int)cp.z * world_const::CHUNK_SIZE;

    // Para cada coluna do chunk, calcula os mapas 2D uma unica vez, seleciona
    // o bioma de maior prioridade e preenche de baixo para cima:
    //   1. Pedra ate altura - profundidade_subsolo
    //   2. Bloco de subsolo do bioma
    //   3. Bloco de superficie do bioma
    //   4. Agua em todo ar abaixo do nivel do mar (Y <= sea_level)
    //   5. Cavernas
    //   6. Features
    // Cache local das 32x32 colunas do chunk para evitar recomputar ruido nas features.
    ColumnInfo local_cols[world_const::CHUNK_SIZE * world_const::CHUNK_SIZE];

    for (int lz = 0; lz < world_const::CHUNK_SIZE; ++lz) {
        for (int lx = 0; lx < world_const::CHUNK_SIZE; ++lx) {
            const float wx = (float)(base_x + lx);
            const float wz = (float)(base_z + lz);

            const float cont = sample_continentalidade(wx, wz);
            const float eros = sample_erosao(wx, wz);
            const float temp = sample_temperatura(wx, wz);
            const float rel  = sample_relevo(wx, wz);

            const int h = compute_height_from_samples(cont, eros, rel);
            const Biome& biome = select_biome(cont, eros, temp);
            const bool freeze = biome.freezes_water;
            const BlockID surf = biome.surface_block;
            const BlockID sub  = biome.subsurface_block;
            const int sub_depth = biome.subsurface_depth;

            ColumnInfo& ci = local_cols[lz * world_const::CHUNK_SIZE + lx];
            ci.height          = h;
            ci.biome           = &biome;
            ci.temperature     = clamp_unit(temp);
            ci.erosion         = clamp_unit(eros);
            ci.continentalness = clamp_unit(cont);

            for (int ly = 0; ly < world_const::CHUNK_SIZE; ++ly) {
                const int wy = base_y + ly;
                if (wy > h) {
                    if (wy <= cfg_.sea_level) {
                        BlockID water = block_id_or("agua");
                        if (freeze && wy == cfg_.sea_level) {
                            water = block_id_or("gelo");   // só a camada de cima congela
                        }
                        chunk.set(lx, ly, lz, water);
                    } else {
                        chunk.set(lx, ly, lz, block_id::AR);
                    }
                } else if (wy == h) {
                    chunk.set(lx, ly, lz, surf);
                } else if (wy >= h - sub_depth) {
                    chunk.set(lx, ly, lz, sub);
                } else {
                    chunk.set(lx, ly, lz, block_id_or("pedra"));
                }
            }
        }
    }

    // Passo 5: Cavernas
    carve_caves(cp, local_cols, chunk);

    // Passo 6: Features (decoracoes do bioma), por ultimo, sobre o terreno pronto.
    if (cfg_.features_enabled) {
        const int M = max_feature_reach_xz_;
        const int chunk_x_end = base_x + world_const::CHUNK_SIZE;
        const int chunk_y_end = base_y + world_const::CHUNK_SIZE;
        const int chunk_z_end = base_z + world_const::CHUNK_SIZE;

        for (int wz = base_z - M; wz < chunk_z_end + M; ++wz) {
            const bool in_z = (wz >= base_z && wz < chunk_z_end);
            for (int wx = base_x - M; wx < chunk_x_end + M; ++wx) {
                const bool in_x = (wx >= base_x && wx < chunk_x_end);
                const bool inside_chunk_xz = in_x && in_z;

                const ColumnInfo col = inside_chunk_xz
                    ? local_cols[(wz - base_z) * world_const::CHUNK_SIZE + (wx - base_x)]
                    : column_info_at(wx, wz);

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
                    if (!feature_should_spawn_at(f, cfg_.seed, wx, wz)) {
                        continue;
                    }

                    // Se o bloco de superficie onde a feature nasce foi escavado por
                    // uma caverna, aborta em TODOS os chunks (inclusive nos vizinhos).
                    if (is_carved_at(wx, col.height, wz)) {
                        continue;
                    }

                    // Regras de colocacao (consultam apenas o terreno).
                    if (f.medium == FeatureMedium::Ar) {
                        if (y0 <= cfg_.sea_level) continue;
                    } else { // Agua
                        if (y0 > cfg_.sea_level) continue;
                        if ((cfg_.sea_level - y0 + 1) < f.min_water_above) continue;
                    }

                    const BlockID surf = col.biome->surface_block;
                    bool base_ok = false;
                    for (BlockID allowed : f.base_blocks) {
                        if (allowed == surf) { base_ok = true; break; }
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
                    if (f.free_sides) {
                        if (surface_height_at(wx + 1, wz) > y0 ||
                            surface_height_at(wx - 1, wz) > y0 ||
                            surface_height_at(wx, wz + 1) > y0 ||
                            surface_height_at(wx, wz - 1) > y0) {
                            continue;
                        }
                    }

                    apply_feature_to_chunk(f, cfg_.seed, wx, y0, wz,
                                           base_x, base_y, base_z, chunk);
                }
            }
        }
    }

    chunk.generated = true;
    chunk.needsMesh = true;
    // `dirty` fica como estava: geracao nao e modificacao do jogador.
}