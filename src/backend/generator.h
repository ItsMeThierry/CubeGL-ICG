#pragma once

#include "config.h"
#include "chunk.h"
#include "biome_features.h"

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

// Forward declaration para nao vazar o FastNoiseLite no header.
class FastNoiseLite;

// Faixa [min, max] de um parametro climatico/geografico de bioma.
struct BiomeRange {
    float min = -1.0e9f;
    float max =  1.0e9f;

    bool contains(float v) const { return v >= min && v <= max; }
};

// Definicao de um bioma carregado de biomas/*.json (RF-04).
struct Biome {
    std::string name             = "planicie";
    int         priority         = 0;
    BiomeRange  temperature      = {};
    BiomeRange  erosion          = {};
    BiomeRange  continentalness  = {};
    BlockID     surface_block    = block_id_or("grama");
    BlockID     subsurface_block = block_id_or("terra");
    int         subsurface_depth = 4;
    bool        freezes_water    = false;
    std::vector<std::string> feature_dirs;
    std::vector<Feature>     features;
};

// Gerador de mundo procedural.
//
// Usa quatro mapas 2D de Perlin/FBM (continentalidade, erosao, temperatura
// e relevo), curvas de altura por partes do config.json e biomas carregados
// de biomas/*.json.
//
// O gerador e SEM ESTADO por chunk: generate_chunk(cp, chunk) so depende de
// (cp, seed, biomas). Isso permite regenerar um chunk nao modificado sem
// salvar em disco.

class Generator {
public:
    Generator();
    ~Generator();

    Generator(const Generator&) = delete;
    Generator& operator=(const Generator&) = delete;

    // Inicializa com a config e carrega os biomas de `biomes_dir`.
    // Deriva uma seed por mapa a partir de cfg.seed.
    void init(const Config& cfg, const char* biomes_dir = "biomas");

    // Preenche os blocos do chunk `cp` (que ja deve existir e estar zerado).
    // Nao mexe em luz: a iluminacao e responsabilidade de outra parte.
    void generate_chunk(const ChunkPos& cp, Chunk& chunk) const;

    // Altura da superficie do terreno na coluna (wx, wz), em coordenadas de
    // mundo. Util para posicionar o jogador e (mais tarde) arvores.
    int surface_height_at(int wx, int wz) const;

    // Nome do bioma na coluna (wx, wz). Ponteiro valido enquanto Generator
    // existir (e init() nao for chamado novamente).
    const char* biome_name_at(int wx, int wz) const;

    struct BiomeSample {
        const char* name = "?";
        float temperature     = 0.0f;
        float erosion         = 0.0f;
        float continentalness = 0.0f;
    };
    BiomeSample biome_sample_at(int wx, int wz) const;

    // Informacoes completas da coluna (wx, wz) sem precisar gerar o chunk.
    struct ColumnInfo {
        int          height          = 1;
        const Biome* biome           = nullptr;
        float        temperature     = 0.0f;
        float        erosion         = 0.0f;
        float        continentalness = 0.0f;
    };
    ColumnInfo column_info_at(int wx, int wz) const;

private:
    // --- ruido 2D ---
    float sample_continentalidade(float wx, float wz) const;
    float sample_erosao(float wx, float wz) const;
    float sample_temperatura(float wx, float wz) const;
    float sample_relevo(float wx, float wz) const;

    // --- curvas ---
    // Interpolacao linear por partes sobre cfg.curves_X (pares x,y ordenados).
    static float eval_curve(const std::vector<std::pair<float, float>>& c,
                            float x);

    // --- biomas ---
    void load_biomes(const char* biomes_dir);
    const Biome& select_biome(float cont, float eros, float temp) const;

    // Altura final do terreno na coluna (inteira, ja com clamp).
    int compute_height_from_samples(float cont, float eros, float rel) const;
    int compute_height(int wx, int wz) const;

    // --- cavernas ---
    bool is_carved_at(int wx, int wy, int wz) const;
    void carve_caves(const ChunkPos& cp,
                     const ColumnInfo* local_cols,
                     Chunk& chunk) const;

    Config cfg_{};

    // FastNoiseLite por mapa. `unique_ptr` para esconder a implementacao.
    std::unique_ptr<FastNoiseLite> noise_cont_;
    std::unique_ptr<FastNoiseLite> noise_eros_;
    std::unique_ptr<FastNoiseLite> noise_temp_;
    std::unique_ptr<FastNoiseLite> noise_rel_;
    std::unique_ptr<FastNoiseLite> noise_caves_large_;
    std::unique_ptr<FastNoiseLite> noise_tunnel_a_;
    std::unique_ptr<FastNoiseLite> noise_tunnel_b_;

    // Biomas ordenados por prioridade decrescente.
    std::vector<Biome> biomes_;
    Biome              fallback_biome_{};
    int                max_feature_reach_xz_ = 0;
};