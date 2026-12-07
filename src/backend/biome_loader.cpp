#include "biome_loader.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <utility>

namespace {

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

} // namespace

BiomeLoadResult load_biomes_from_dir(const char* biomes_dir) {
    BiomeLoadResult result;
    if (!biomes_dir) return result;

    std::error_code ec;
    if (!std::filesystem::exists(biomes_dir, ec) ||
        !std::filesystem::is_directory(biomes_dir, ec)) {
        std::fprintf(stderr,
            "[biomas] diretorio '%s' nao encontrado; usando bioma padrao.\n",
            biomes_dir);
        return result;
    }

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
                result.max_feature_reach_xz = std::max(result.max_feature_reach_xz, biome_reach);
            }
            result.biomes.push_back(std::move(b));
        }
    }

    std::stable_sort(result.biomes.begin(), result.biomes.end(),
        [](const Biome& a, const Biome& b) {
            return a.priority > b.priority;
        });

    if (result.biomes.empty()) {
        std::fprintf(stderr,
            "[biomas] nenhum bioma valido em '%s'; usando bioma padrao.\n",
            biomes_dir);
    } else {
        result.fallback_biome = result.biomes.front();
    }

    return result;
}

const Biome& select_biome_for_climate(const std::vector<Biome>& biomes,
                                      const Biome& fallback,
                                      float cont,
                                      float eros,
                                      float temp) {
    const float c = clamp_unit(cont);
    const float e = clamp_unit(eros);
    const float t = clamp_unit(temp);

    for (const auto& b : biomes) {
        if (b.continentalness.contains(c) &&
            b.erosion.contains(e) &&
            b.temperature.contains(t)) {
            return b;
        }
    }
    return fallback;
}