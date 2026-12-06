#pragma once

#include "backend.h"
#include "camera.h"
#include "config.h"
#include "heightmap.h"
#include "hud.h"
#include "messages.h"
#include "outline.h"
#include "renderer.h"
#include "shadow.h"
#include "skybox.h"
#include "particles.h"

struct GLFWwindow;

// Coordena janela, loop de renderizacao, entrada e comunicacao com o Backend.
class ClientApp {
public:
    ClientApp() = default;
    ~ClientApp();

    ClientApp(const ClientApp&) = delete;
    ClientApp& operator=(const ClientApp&) = delete;

    bool init(const char* config_path);
    void run();
    void shutdown();

private:
    InputState poll_input();

    Config         cfg_{};
    Backend        backend_;
    GLFWwindow*    win_ = nullptr;
    Camera         cam_{};
    Skybox         sky_{};
    ChunkRenderer  chunk_renderer_;
    ShadowMap      shadow_map_;
    Heightmap      heightmap_;
    BlockOutline   outline_{};
    Hud            hud_{};
    ParticleSystem particles_;

    // Estado de borda para teclas/botoes.
    bool    f3_prev_        = false;
    bool    f5_prev_        = false;
    bool    f6_prev_        = false;
    bool    f11_prev_       = false;
    bool    prev_break_     = false;
    bool    prev_place_     = false;
    bool    prev_time_pause_= false;
    bool    prev_time_accel_= false;
    bool    shadows_enabled_= true;
    bool    pixel_lock_     = true;
    BlockID selected_block_ = 1;
};
