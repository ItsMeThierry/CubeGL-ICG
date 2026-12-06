#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// ---------------------------------------------------------------------------
// Configuracao carregada de config.json.
//
// Campos das proximas partes (biomas em JSON, cavernas, ciclo dia/noite mais
// completo) serao adicionados conforme forem necessarios. Chaves desconhecidas
// no JSON sao ignoradas; chaves com tipo errado geram aviso e usam o default.
// ---------------------------------------------------------------------------

// Parametros de um mapa de ruido 2D/3D.
struct NoiseMapConfig {
    float frequency = 0.001f;
    int   octaves   = 4;
    // Usados apenas por cavernas (semana 2), por ora nao lidos pelo gerador.
    float threshold = 0.0f;
    float epsilon   = 0.0f;
};

struct NoiseConfig {
    NoiseMapConfig continental;
    NoiseMapConfig erosion;
    NoiseMapConfig temperature;
    NoiseMapConfig relief;
    NoiseMapConfig caves_large;
    NoiseMapConfig tunnels;
};

// Fatores de sombreamento por face (secao 5.3). A ordem dos campos segue a
// convencao de face_index (topo, base, leste, oeste, sul, norte) apenas para
// documentacao; no shader o mapeamento e feito por indice de face.
struct FaceShading {
    float topo  = 1.0f;
    float base  = 0.5f;
    float leste = 0.8f;
    float oeste = 0.6f;
    float sul   = 0.9f;
    float norte = 0.7f;
};

// Par (x, y) de uma curva linear por partes.
using CurvePoint = std::pair<float, float>;

struct Config {
    // janela
    int   win_w = 1280;
    int   win_h = 720;
    bool  vsync = true;
    bool  fullscreen = true; 
    float fov   = 70.0f;

    // jogador
    float player_speed         = 12.0f;
    float player_shift_mult    = 3.0f;
    float player_sensitivity   = 0.1f;
    float player_raycast_range = 8.0f;

    // mundo
    std::uint32_t seed       = 12345;
    std::string   world_name = "mundo1";
    int  chunk_radius        = 5;
    int  sea_level           = 96;
    int  cave_surface_margin = 6;
    bool features_enabled    = true;

    // ruido
    NoiseConfig noise;

    // curvas (pares x,y ordenados por x)
    std::vector<CurvePoint> curve_continentalidade;
    std::vector<CurvePoint> curve_erosao;

    // ciclo dia/noite
    float day_duration_s      = 240.0f;
    float day_initial_t       = 0.35f;
    float sun_orbit_tilt_deg  = 25.0f;

    // fog
    float fog_start_relative = 0.6f;

    // iluminacao local, texel snap e lanternas (secao 5.4)
    bool  pixel_lock        = true;
    int   texels_per_block  = 16;
    float ambient_min       = 0.04f;
    int   lights_per_chunk  = 8;
    float lantern_radius    = 12.0f;
    float lantern_intensity = 1.5f;
    FaceShading face_shading;

    // shadow map (secao 5.5)
    bool  shadows_enabled     = true;
    int   shadow_resolution   = 2048;
    float shadow_range_blocks = 64.0f;
    float shadow_hysteresis   = 8.0f;
    int   shadow_sun_steps    = 180;

    // texturas (secao 5.3)
    std::string textures_dir     = "assets/texturas";
    bool        save_atlas_debug = false;
};

// Carrega o config.json do diretorio de trabalho. Se falhar, mantem os
// defaults e imprime uma mensagem clara em stderr (RNF-08).
// Retorna true se carregou com sucesso.
bool config_load(const char* path, Config& out);