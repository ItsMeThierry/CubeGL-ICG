// src/backend/generator.cpp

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

    auto read_block = [&](const char* key, BlockID& dst) {
        if (!j.contains(key)) return;
        if (!j[key].is_number_integer()) {
            std::fprintf(stderr, "[biomas] '%s.%s' deveria ser inteiro\n",
                         out.name.c_str(), key);
            return;
        }
        int id = j[key].get<int>();
        if (id < 0 || id >= block_id::MAX_BLOCKS) {
            std::fprintf(stderr, "[biomas] '%s.%s' ID de bloco invalido (%d)\n",
                         out.name.c_str(), key, id);
            return;
        }
        dst = (BlockID)id;
    };

    read_block("bloco_superficie", out.surface_block);
    read_block("bloco_subsolo",    out.subsurface_block);

    if (j.contains("profundidade_subsolo") &&
        j["profundidade_subsolo"].is_number_integer()) {
        out.subsurface_depth = std::max(0, j["profundidade_subsolo"].get<int>());
    }

    return true;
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

    load_biomes(biomes_dir);
}

void Generator::load_biomes(const char* biomes_dir) {
    biomes_.clear();
    fallback_biome_ = Biome{};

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

// --- Altura e bioma ---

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
    // (Cavernas ficam para depois.)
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
            const BlockID surf = biome.surface_block;
            const BlockID sub  = biome.subsurface_block;
            const int sub_depth = biome.subsurface_depth;

            for (int ly = 0; ly < world_const::CHUNK_SIZE; ++ly) {
                const int wy = base_y + ly;
                if (wy > h) {
                    if (wy <= cfg_.sea_level) {
                        chunk.set(lx, ly, lz, block_id_or("agua"));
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

    chunk.generated = true;
    chunk.needsMesh = true;
    // `dirty` fica como estava: geracao nao e modificacao do jogador.
}