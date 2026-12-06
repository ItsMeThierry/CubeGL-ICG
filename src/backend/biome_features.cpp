#include "biome_features.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>

namespace {

using json = nlohmann::json;

std::uint32_t fnv1a_32(const std::string& s) {
    std::uint32_t h = 2166136261u;
    for (unsigned char c : s) {
        h ^= c;
        h *= 16777619u;
    }
    return h;
}

std::uint32_t mix_u32(std::uint32_t h) {
    h ^= h >> 16;
    h *= 0x85ebca6bu;
    h ^= h >> 13;
    h *= 0xc2b2ae35u;
    h ^= h >> 16;
    return h;
}

// Hash deterministico de (seed, nome da feature, x, z, indice).
std::uint32_t feature_hash(std::uint32_t seed,
                           std::uint32_t name_hash,
                           int x, int z, int idx) {
    std::uint32_t h = seed ^ name_hash;
    h = mix_u32(h ^ (std::uint32_t)x * 0x9e3779b1u);
    h = mix_u32(h ^ (std::uint32_t)z * 0x85ebca77u);
    h = mix_u32(h ^ (std::uint32_t)idx * 0xc2b2ae3du);
    return h;
}

float hash_float01(std::uint32_t seed, std::uint32_t name_hash,
                   int x, int z, int idx) {
    std::uint32_t h = feature_hash(seed, name_hash, x, z, idx);
    // 24 bits de mantissa -> [0, 1)
    return (float)(h >> 8) * (1.0f / 16777216.0f);
}

int hash_range(std::uint32_t seed, std::uint32_t name_hash,
               int x, int z, int idx, int min_v, int max_v) {
    if (max_v <= min_v) return min_v;
    std::uint32_t h = feature_hash(seed, name_hash, x, z, idx);
    std::uint32_t span = (std::uint32_t)(max_v - min_v + 1);
    return min_v + (int)(h % span);
}

void log_err(const std::string& file, const char* field, const char* msg) {
    std::fprintf(stderr, "[features] %s (campo '%s'): %s\n",
                 file.c_str(), field, msg);
}

bool read_block_name(const json& val, const std::string& file,
                     const char* field, BlockID& out_id) {
    if (!val.is_string()) {
        log_err(file, field, "deveria ser o nome interno (string) do bloco");
        return false;
    }
    const std::string name = val.get<std::string>();
    if (!block_find_id(name, out_id)) {
        std::fprintf(stderr, "[features] %s (campo '%s'): bloco '%s' nao existe\n",
                     file.c_str(), field, name.c_str());
        return false;
    }
    return true;
}

bool read_float_range(const json& obj, const std::string& file,
                      const char* field, bool& has, float& min_v, float& max_v) {
    if (!obj.contains(field)) return true;
    const json& r = obj[field];
    if (!r.is_object()) {
        log_err(file, field, "deveria ser objeto {min, max}");
        return false;
    }
    if (!r.contains("min") || !r["min"].is_number() ||
        !r.contains("max") || !r["max"].is_number()) {
        log_err(file, field, "precisa de 'min' e 'max' numericos");
        return false;
    }
    min_v = r["min"].get<float>();
    max_v = r["max"].get<float>();
    if (min_v > max_v) {
        log_err(file, field, "'min' nao pode ser maior que 'max'");
        return false;
    }
    has = true;
    return true;
}

bool read_int_pair(const json& arr, const std::string& file,
                   const char* field, int& min_v, int& max_v) {
    if (!arr.is_array() || arr.size() != 2 ||
        !arr[0].is_number_integer() || !arr[1].is_number_integer()) {
        log_err(file, field, "deveria ser um array [min, max] de inteiros");
        return false;
    }
    min_v = arr[0].get<int>();
    max_v = arr[1].get<int>();
    if (min_v > max_v || min_v < 1) {
        log_err(file, field, "faixa invalida (exige 1 <= min <= max)");
        return false;
    }
    return true;
}

bool parse_feature_file(const std::filesystem::path& path, Feature& out) {
    const std::string file_str = path.string();
    std::ifstream f(path);
    if (!f) {
        std::fprintf(stderr, "[features] nao foi possivel abrir '%s'\n",
                     file_str.c_str());
        return false;
    }

    json j;
    try {
        f >> j;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "[features] JSON invalido em '%s': %s\n",
                     file_str.c_str(), e.what());
        return false;
    }

    if (!j.is_object()) {
        log_err(file_str, "<raiz>", "deveria ser um objeto JSON");
        return false;
    }

    out = Feature{};
    out.name = path.stem().string();
    if (j.contains("nome")) {
        if (!j["nome"].is_string() || j["nome"].get<std::string>().empty()) {
            log_err(file_str, "nome", "deveria ser uma string nao vazia");
            return false;
        }
        out.name = j["nome"].get<std::string>();
    }
    out.name_hash = fnv1a_32(out.name);

    if (j.contains("ordem")) {
        if (!j["ordem"].is_number_integer()) {
            log_err(file_str, "ordem", "deveria ser inteiro");
            return false;
        }
        out.order = j["ordem"].get<int>();
    }

    if (!j.contains("tipo") || !j["tipo"].is_string()) {
        log_err(file_str, "tipo", "campo obrigatorio (planta, coluna ou arvore)");
        return false;
    }
    const std::string tipo_str = j["tipo"].get<std::string>();
    if (tipo_str == "planta")      out.type = FeatureType::Planta;
    else if (tipo_str == "coluna") out.type = FeatureType::Coluna;
    else if (tipo_str == "arvore") out.type = FeatureType::Arvore;
    else {
        log_err(file_str, "tipo", "tipo desconhecido (use planta, coluna ou arvore)");
        return false;
    }

    // distribuicao
    if (!j.contains("distribuicao") || !j["distribuicao"].is_object()) {
        log_err(file_str, "distribuicao", "objeto obrigatorio");
        return false;
    }
    const json& dist = j["distribuicao"];
    if (!dist.contains("modo") || !dist["modo"].is_string()) {
        log_err(file_str, "distribuicao.modo", "campo obrigatorio (coluna ou grade)");
        return false;
    }
    const std::string modo = dist["modo"].get<std::string>();
    if (modo == "coluna") {
        out.dist_mode = FeatureDistMode::Coluna;
    } else if (modo == "grade") {
        out.dist_mode = FeatureDistMode::Grade;
        if (!dist.contains("celula") || !dist["celula"].is_number_integer() ||
            dist["celula"].get<int>() < 1) {
            log_err(file_str, "distribuicao.celula", "inteiro >= 1 obrigatorio para modo grade");
            return false;
        }
        out.dist_cell = dist["celula"].get<int>();
    } else {
        log_err(file_str, "distribuicao.modo", "use 'coluna' ou 'grade'");
        return false;
    }
    if (!dist.contains("probabilidade") || !dist["probabilidade"].is_number()) {
        log_err(file_str, "distribuicao.probabilidade", "numero obrigatorio em [0, 1]");
        return false;
    }
    out.dist_probability = dist["probabilidade"].get<float>();
    if (out.dist_probability < 0.0f || out.dist_probability > 1.0f) {
        log_err(file_str, "distribuicao.probabilidade", "deve estar entre 0 e 1");
        return false;
    }

    // colocacao
    if (!j.contains("colocacao") || !j["colocacao"].is_object()) {
        log_err(file_str, "colocacao", "objeto obrigatorio");
        return false;
    }
    const json& col = j["colocacao"];
    if (!col.contains("bloco_base") || !col["bloco_base"].is_array() ||
        col["bloco_base"].empty()) {
        log_err(file_str, "colocacao.bloco_base", "lista nao vazia de nomes de bloco obrigatoria");
        return false;
    }
    for (const auto& bitem : col["bloco_base"]) {
        BlockID bid = block_id::AR;
        if (!read_block_name(bitem, file_str, "colocacao.bloco_base", bid)) {
            return false;
        }
        out.base_blocks.push_back(bid);
    }

    if (col.contains("meio")) {
        if (!col["meio"].is_string()) {
            log_err(file_str, "colocacao.meio", "deveria ser 'ar' ou 'agua'");
            return false;
        }
        const std::string m = col["meio"].get<std::string>();
        if (m == "ar")        out.medium = FeatureMedium::Ar;
        else if (m == "agua") out.medium = FeatureMedium::Agua;
        else {
            log_err(file_str, "colocacao.meio", "valor invalido (use 'ar' ou 'agua')");
            return false;
        }
    }
    if (col.contains("agua_acima_min")) {
        if (!col["agua_acima_min"].is_number_integer() ||
            col["agua_acima_min"].get<int>() < 1) {
            log_err(file_str, "colocacao.agua_acima_min", "deveria ser inteiro >= 1");
            return false;
        }
        out.min_water_above = col["agua_acima_min"].get<int>();
    }
    if (col.contains("altura")) {
        const json& hr = col["altura"];
        if (!hr.is_object() ||
            !hr.contains("min") || !hr["min"].is_number_integer() ||
            !hr.contains("max") || !hr["max"].is_number_integer()) {
            log_err(file_str, "colocacao.altura", "precisa de 'min' e 'max' inteiros");
            return false;
        }
        out.height_min = hr["min"].get<int>();
        out.height_max = hr["max"].get<int>();
        if (out.height_min > out.height_max) {
            log_err(file_str, "colocacao.altura", "'min' nao pode ser maior que 'max'");
            return false;
        }
        out.has_height_range = true;
    }
    if (!read_float_range(col, file_str, "temperatura",
                          out.has_temp_range, out.temp_min, out.temp_max) ||
        !read_float_range(col, file_str, "erosao",
                          out.has_eros_range, out.eros_min, out.eros_max) ||
        !read_float_range(col, file_str, "continentalidade",
                          out.has_cont_range, out.cont_min, out.cont_max)) {
        return false;
    }
    if (col.contains("laterais_livres")) {
        if (!col["laterais_livres"].is_boolean()) {
            log_err(file_str, "colocacao.laterais_livres", "deveria ser booleano");
            return false;
        }
        out.free_sides = col["laterais_livres"].get<bool>();
    }

    // geracao
    if (!j.contains("geracao") || !j["geracao"].is_object()) {
        log_err(file_str, "geracao", "objeto obrigatorio");
        return false;
    }
    const json& gen = j["geracao"];

    if (out.type == FeatureType::Planta) {
        if (!gen.contains("bloco") ||
            !read_block_name(gen["bloco"], file_str, "geracao.bloco", out.block)) {
            return false;
        }
        out.reach_xz = 0;
        out.reach_y_min = 0;
        out.reach_y_max = 0;
    } else if (out.type == FeatureType::Coluna) {
        if (!gen.contains("bloco") ||
            !read_block_name(gen["bloco"], file_str, "geracao.bloco", out.block)) {
            return false;
        }
        if (!gen.contains("altura") ||
            !read_int_pair(gen["altura"], file_str, "geracao.altura",
                           out.col_height_min, out.col_height_max)) {
            return false;
        }
        out.reach_xz = 0;
        out.reach_y_min = 0;
        out.reach_y_max = out.col_height_max - 1;
    } else { // Arvore
        if (!gen.contains("tronco") || !gen["tronco"].is_object()) {
            log_err(file_str, "geracao.tronco", "objeto obrigatorio");
            return false;
        }
        const json& tr = gen["tronco"];
        if (!tr.contains("bloco") ||
            !read_block_name(tr["bloco"], file_str, "geracao.tronco.bloco", out.trunk_block)) {
            return false;
        }
        if (!tr.contains("altura") ||
            !read_int_pair(tr["altura"], file_str, "geracao.tronco.altura",
                           out.trunk_height_min, out.trunk_height_max)) {
            return false;
        }

        if (!gen.contains("copa") || !gen["copa"].is_object()) {
            log_err(file_str, "geracao.copa", "objeto obrigatorio");
            return false;
        }
        const json& cp = gen["copa"];
        if (!cp.contains("bloco") ||
            !read_block_name(cp["bloco"], file_str, "geracao.copa.bloco", out.crown_block)) {
            return false;
        }
        if (!cp.contains("forma") || !cp["forma"].is_string()) {
            log_err(file_str, "geracao.copa.forma", "campo obrigatorio ('esfera' ou 'cone')");
            return false;
        }
        const std::string forma = cp["forma"].get<std::string>();
        if (forma == "esfera") {
            out.crown_shape = FeatureCrownShape::Esfera;
            if (!cp.contains("raio") || !cp["raio"].is_number() ||
                cp["raio"].get<float>() <= 0.0f) {
                log_err(file_str, "geracao.copa.raio", "numero > 0 obrigatorio");
                return false;
            }
            out.crown_radius = cp["raio"].get<float>();
            if (cp.contains("centro_y")) {
                if (!cp["centro_y"].is_number_integer()) {
                    log_err(file_str, "geracao.copa.centro_y", "deveria ser inteiro");
                    return false;
                }
                out.crown_center_y = cp["centro_y"].get<int>();
            }
            if (cp.contains("irregularidade")) {
                if (!cp["irregularidade"].is_number()) {
                    log_err(file_str, "geracao.copa.irregularidade", "deveria ser numero em [0, 1]");
                    return false;
                }
                out.crown_irregularity = cp["irregularidade"].get<float>();
                if (out.crown_irregularity < 0.0f || out.crown_irregularity > 1.0f) {
                    log_err(file_str, "geracao.copa.irregularidade", "deve estar entre 0 e 1");
                    return false;
                }
            }
            const int r_ceil = (int)std::ceil(out.crown_radius);
            out.reach_xz = r_ceil;
            const int min_crown = (out.trunk_height_min - 1) + out.crown_center_y - r_ceil;
            const int max_crown = (out.trunk_height_max - 1) + out.crown_center_y + r_ceil;
            out.reach_y_min = std::min(0, min_crown);
            out.reach_y_max = std::max(out.trunk_height_max - 1, max_crown);
        } else if (forma == "cone") {
            out.crown_shape = FeatureCrownShape::Cone;
            if (!cp.contains("raio_base") || !cp["raio_base"].is_number_integer() ||
                cp["raio_base"].get<int>() < 0) {
                log_err(file_str, "geracao.copa.raio_base", "inteiro >= 0 obrigatorio");
                return false;
            }
            if (!cp.contains("altura_copa") || !cp["altura_copa"].is_number_integer() ||
                cp["altura_copa"].get<int>() < 1) {
                log_err(file_str, "geracao.copa.altura_copa", "inteiro >= 1 obrigatorio");
                return false;
            }
            out.crown_base_radius = cp["raio_base"].get<int>();
            out.crown_height      = cp["altura_copa"].get<int>();
            out.reach_xz          = out.crown_base_radius;
            const int min_crown   = out.trunk_height_min - (out.crown_height - 1);
            out.reach_y_min       = std::min(0, min_crown);
            out.reach_y_max       = out.trunk_height_max; // ponta fica 1 acima do topo do tronco
        } else {
            log_err(file_str, "geracao.copa.forma", "forma desconhecida (use 'esfera' ou 'cone')");
            return false;
        }
    }

    return true;
}

inline void try_place_in_chunk(int wx, int wy, int wz,
                               int base_x, int base_y, int base_z,
                               Chunk& chunk, BlockID bid) {
    const int lx = wx - base_x;
    const int ly = wy - base_y;
    const int lz = wz - base_z;
    if (lx < 0 || lx >= world_const::CHUNK_SIZE ||
        ly < 0 || ly >= world_const::CHUNK_SIZE ||
        lz < 0 || lz >= world_const::CHUNK_SIZE) {
        return;
    }
    const BlockID cur = chunk.get(lx, ly, lz);
    if (cur == block_id::AR || block_info(cur).substituivel) {
        chunk.set(lx, ly, lz, bid);
    }
}

} // namespace

bool load_features_from_dirs(const std::vector<std::string>& dirs,
                             const std::string& biome_name,
                             std::vector<Feature>& out_features,
                             int& out_max_reach_xz) {
    out_features.clear();
    out_max_reach_xz = 0;

    bool ok = true;
    std::error_code ec;
    std::vector<std::filesystem::path> files;

    for (const auto& dir : dirs) {
        if (!std::filesystem::exists(dir, ec) ||
            !std::filesystem::is_directory(dir, ec)) {
            std::fprintf(stderr,
                "[features] bioma '%s': pasta_features '%s' nao encontrada.\n",
                biome_name.c_str(), dir.c_str());
            ok = false;
            continue;
        }
        for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
            if (!entry.is_regular_file(ec)) continue;
            if (entry.path().extension() == ".json") {
                files.push_back(entry.path());
            }
        }
    }

    std::sort(files.begin(), files.end());

    for (const auto& p : files) {
        Feature feat;
        if (parse_feature_file(p, feat)) {
            out_max_reach_xz = std::max(out_max_reach_xz, feat.reach_xz);
            out_features.push_back(std::move(feat));
        } else {
            ok = false;
        }
    }

    std::stable_sort(out_features.begin(), out_features.end(),
        [](const Feature& a, const Feature& b) {
            return a.order < b.order;
        });

    return ok;
}

bool feature_should_spawn_at(const Feature& f, std::uint32_t seed, int wx, int wz) {
    if (f.dist_probability <= 0.0f) return false;

    if (f.dist_mode == FeatureDistMode::Coluna) {
        const float r = hash_float01(seed, f.name_hash, wx, wz, 0);
        return r < f.dist_probability;
    }

    // Modo grade: uma tentativa por celula C x C.
    const int C = f.dist_cell;
    const int gx = floor_div(wx, C);
    const int gz = floor_div(wz, C);
    const int ox = (int)(feature_hash(seed, f.name_hash, gx, gz, 0) % (std::uint32_t)C);
    const int oz = (int)(feature_hash(seed, f.name_hash, gx, gz, 1) % (std::uint32_t)C);
    if (wx != gx * C + ox || wz != gz * C + oz) {
        return false;
    }
    const float r = hash_float01(seed, f.name_hash, wx, wz, 2);
    return r < f.dist_probability;
}

void apply_feature_to_chunk(const Feature& f,
                            std::uint32_t seed,
                            int wx, int y0, int wz,
                            int base_x, int base_y, int base_z,
                            Chunk& chunk) {
    if (f.type == FeatureType::Planta) {
        try_place_in_chunk(wx, y0, wz, base_x, base_y, base_z, chunk, f.block);
        return;
    }

    if (f.type == FeatureType::Coluna) {
        const int h = hash_range(seed, f.name_hash, wx, wz, 10,
                                 f.col_height_min, f.col_height_max);
        for (int dy = 0; dy < h; ++dy) {
            try_place_in_chunk(wx, y0 + dy, wz, base_x, base_y, base_z, chunk, f.block);
        }
        return;
    }

    // Arvore
    const int trunk_h = hash_range(seed, f.name_hash, wx, wz, 10,
                                   f.trunk_height_min, f.trunk_height_max);
    for (int dy = 0; dy < trunk_h; ++dy) {
        try_place_in_chunk(wx, y0 + dy, wz, base_x, base_y, base_z, chunk, f.trunk_block);
    }

    const int trunk_top = y0 + trunk_h - 1;

    if (f.crown_shape == FeatureCrownShape::Esfera) {
        const int cy = trunk_top + f.crown_center_y;
        const float r = f.crown_radius;
        const float r2 = r * r;
        const float inner_r = std::max(0.0f, r - 1.0f);
        const float inner_r2 = inner_r * inner_r;
        const int ri = (int)std::ceil(r);

        for (int dy = -ri; dy <= ri; ++dy) {
            const int wy = cy + dy;
            if (wy < base_y || wy >= base_y + world_const::CHUNK_SIZE) continue;
            for (int dz = -ri; dz <= ri; ++dz) {
                const int p_wz = wz + dz;
                if (p_wz < base_z || p_wz >= base_z + world_const::CHUNK_SIZE) continue;
                for (int dx = -ri; dx <= ri; ++dx) {
                    const int p_wx = wx + dx;
                    if (p_wx < base_x || p_wx >= base_x + world_const::CHUNK_SIZE) continue;

                    const float d2 = (float)(dx * dx + dy * dy + dz * dz);
                    if (d2 > r2) continue;

                    if (f.crown_irregularity > 0.0f && d2 > inner_r2) {
                        // Indice unico deterministico por voxel relativo da copa
                        const int v_idx = 100 + ((dy + 16) * 1024) + ((dz + 16) * 32) + (dx + 16);
                        const float chance = hash_float01(seed, f.name_hash, wx, wz, v_idx);
                        if (chance < f.crown_irregularity) continue;
                    }
                    try_place_in_chunk(p_wx, wy, p_wz, base_x, base_y, base_z,
                                       chunk, f.crown_block);
                }
            }
        }
    } else { // Cone
        const int tip_y = trunk_top + 1;
        const int H = f.crown_height;
        const int rb = f.crown_base_radius;
        for (int k = 0; k < H; ++k) {
            const int wy = tip_y - k;
            if (wy < base_y || wy >= base_y + world_const::CHUNK_SIZE) continue;
            const int rad = (H > 1)
                ? (int)std::lround((float)k * (float)rb / (float)(H - 1))
                : rb;
            const int rad2 = rad * rad;
            for (int dz = -rad; dz <= rad; ++dz) {
                const int p_wz = wz + dz;
                if (p_wz < base_z || p_wz >= base_z + world_const::CHUNK_SIZE) continue;
                for (int dx = -rad; dx <= rad; ++dx) {
                    const int p_wx = wx + dx;
                    if (p_wx < base_x || p_wx >= base_x + world_const::CHUNK_SIZE) continue;
                    if (dx * dx + dz * dz <= rad2) {
                        try_place_in_chunk(p_wx, wy, p_wz, base_x, base_y, base_z,
                                           chunk, f.crown_block);
                    }
                }
            }
        }
    }
}
