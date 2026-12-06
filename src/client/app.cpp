#include "app.h"
#include "window.h"

#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {

// Direcao do sol quantizada em `steps` passos por dia (secao 5.5 e 5.6).
// t = 0.25 -> nascer (+X), t = 0.50 -> a pino (+Y), t = 0.75 -> poente (-X).
glm::vec3 compute_sun_dir(float time_of_day, int steps, float tilt_deg, int& out_step) {
    steps = std::max(steps, 1);
    int step = (int)std::floor(time_of_day * (float)steps) % steps;
    if (step < 0) step += steps;
    out_step = step;

    const float qt = ((float)step + 0.5f) / (float)steps;
    const float angle = 2.0f * 3.14159265358979323846f * (qt - 0.25f);
    const float tilt  = glm::radians(tilt_deg);

    // Orbita no plano XY inclinada em Z para sombras diagonais.
    glm::vec3 dir(
        std::cos(angle),
        std::sin(angle) * std::cos(tilt),
        std::sin(angle) * std::sin(tilt)
    );
    return glm::normalize(dir);
}

} // namespace

ClientApp::~ClientApp() {
    shutdown();
}

bool ClientApp::init(const char* config_path) {
    config_load(config_path, cfg_); // tolerante a falha; usa defaults

    if (!backend_.init(config_path)) {
        std::fprintf(stderr, "[app] falha ao iniciar backend\n");
        return false;
    }

    WindowConfig wcfg;
    wcfg.width      = cfg_.win_w;
    wcfg.height     = cfg_.win_h;
    wcfg.vsync      = cfg_.vsync;
    wcfg.fullscreen = cfg_.fullscreen;

    win_ = window_create(wcfg);
    if (!win_) return false;

    cam_.fov         = cfg_.fov;
    shadows_enabled_ = cfg_.shadows_enabled;
    pixel_lock_      = cfg_.pixel_lock;

    if (!sky_.init()) {
        shutdown();
        return false;
    }

    if (!chunk_renderer_.init("assets/shaders/chunk.vert",
                              "assets/shaders/chunk.frag",
                              "assets/texturas/atlas.png",
                              cfg_)) {
        std::fprintf(stderr, "[app] falha ao iniciar ChunkRenderer\n");
        shutdown();
        return false;
    }

    if (!outline_.init()) {
        shutdown();
        return false;
    }

    if (!heightmap_.init(cfg_.chunk_radius)) {
        shutdown();
        return false;
    }

    if (!shadow_map_.init(cfg_)) {
        std::fprintf(stderr, "[app] falha ao iniciar ShadowMap\n");
        shutdown();
        return false;
    }

    if (!hud_.init()) {
        shutdown();
        return false;
    }
    
    if (!particles_.init()) {
        std::fprintf(stderr, "[app] falha ao iniciar ParticleSystem\n");
        shutdown();
        return false;
    }

    window_set_capture(win_, true);
    backend_.start();
    return true;
}

InputState ClientApp::poll_input() {
    if (glfwGetKey(win_, GLFW_KEY_ESCAPE) == GLFW_PRESS)
        glfwSetWindowShouldClose(win_, GLFW_TRUE);

    // HUD toggle (F3).
    bool f3_now = glfwGetKey(win_, GLFW_KEY_F3) == GLFW_PRESS;
    if (f3_now && !f3_prev_) hud_.visible = !hud_.visible;
    f3_prev_ = f3_now;

    // Sombras toggle (F5).
    bool f5_now = glfwGetKey(win_, GLFW_KEY_F5) == GLFW_PRESS;
    if (f5_now && !f5_prev_) {
        shadows_enabled_ = !shadows_enabled_;
        if (shadows_enabled_) shadow_map_.invalidate();
    }
    f5_prev_ = f5_now;

    // Pixel-lock toggle (F6).
    bool f6_now = glfwGetKey(win_, GLFW_KEY_F6) == GLFW_PRESS;
    if (f6_now && !f6_prev_) pixel_lock_ = !pixel_lock_;
    f6_prev_ = f6_now;

    // Fullscreen toggle (F11).
    bool f11_now = glfwGetKey(win_, GLFW_KEY_F11) == GLFW_PRESS;
    if (f11_now && !f11_prev_) window_toggle_fullscreen(win_);
    f11_prev_ = f11_now;

    // Recaptura do mouse. So processa clique de quebrar/colocar quando ja capturado.
    const bool cursor_captured =
        glfwGetInputMode(win_, GLFW_CURSOR) == GLFW_CURSOR_DISABLED;
    if (glfwGetMouseButton(win_, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS &&
        !cursor_captured) {
        window_set_capture(win_, true);
    }

    InputState in{};
    if (glfwGetKey(win_, GLFW_KEY_W) == GLFW_PRESS) in.move_forward += 1.0f;
    if (glfwGetKey(win_, GLFW_KEY_S) == GLFW_PRESS) in.move_forward -= 1.0f;
    if (glfwGetKey(win_, GLFW_KEY_D) == GLFW_PRESS) in.move_right   += 1.0f;
    if (glfwGetKey(win_, GLFW_KEY_A) == GLFW_PRESS) in.move_right   -= 1.0f;
    if (glfwGetKey(win_, GLFW_KEY_SPACE) == GLFW_PRESS)        in.move_up += 1.0f;
    if (glfwGetKey(win_, GLFW_KEY_LEFT_CONTROL) == GLFW_PRESS) in.move_up -= 1.0f;
    in.shift_held = glfwGetKey(win_, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS;

    double mdx = 0.0, mdy = 0.0;
    window_get_mouse_delta(win_, mdx, mdy);
    in.mouse_dx = (float)mdx;
    in.mouse_dy = (float)mdy;

    bool b_break = cursor_captured &&
        glfwGetMouseButton(win_, GLFW_MOUSE_BUTTON_LEFT)  == GLFW_PRESS;
    bool b_place = cursor_captured &&
        glfwGetMouseButton(win_, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;
    in.break_pressed = b_break && !prev_break_;
    in.place_pressed = b_place && !prev_place_;
    prev_break_ = b_break;
    prev_place_ = b_place;

    if (glfwGetKey(win_, GLFW_KEY_1) == GLFW_PRESS) selected_block_ = block_id::PLACEABLE_KEYS[0];
    if (glfwGetKey(win_, GLFW_KEY_2) == GLFW_PRESS) selected_block_ = block_id::PLACEABLE_KEYS[1];
    if (glfwGetKey(win_, GLFW_KEY_3) == GLFW_PRESS) selected_block_ = block_id::PLACEABLE_KEYS[2];
    if (glfwGetKey(win_, GLFW_KEY_4) == GLFW_PRESS) selected_block_ = block_id::PLACEABLE_KEYS[3];
    if (glfwGetKey(win_, GLFW_KEY_5) == GLFW_PRESS) selected_block_ = block_id::PLACEABLE_KEYS[4];
    if (glfwGetKey(win_, GLFW_KEY_6) == GLFW_PRESS) selected_block_ = block_id::PLACEABLE_KEYS[5];
    if (glfwGetKey(win_, GLFW_KEY_7) == GLFW_PRESS) selected_block_ = block_id::PLACEABLE_KEYS[6];
    if (glfwGetKey(win_, GLFW_KEY_8) == GLFW_PRESS) selected_block_ = block_id::PLACEABLE_KEYS[7];
    if (glfwGetKey(win_, GLFW_KEY_9) == GLFW_PRESS) selected_block_ = block_id::PLACEABLE_KEYS[8];
    in.selected_block = selected_block_;

    bool tp = glfwGetKey(win_, GLFW_KEY_LEFT_BRACKET)  == GLFW_PRESS;
    bool ta = glfwGetKey(win_, GLFW_KEY_RIGHT_BRACKET) == GLFW_PRESS;
    if (tp && !prev_time_pause_) in.time_pause_toggle = true;
    prev_time_pause_ = tp;
    if (ta && !prev_time_accel_) in.time_speed_delta += 1.0f;
    prev_time_accel_ = ta;

    return in;
}

void ClientApp::run() {
    // Cores provisorias do ceu (semana 4 interpola do tempo do dia).
    const glm::vec3 zenith(0.239f, 0.482f, 0.851f);
    const glm::vec3 horizon(0.749f, 0.890f, 1.000f);

    // Orcamento de uploads por frame (documento: "por exemplo, 4 chunks").
    const int UPLOAD_BUDGET_PER_FRAME = 4;

    double last = glfwGetTime();
    double fps_timer = 0.0;
    int fps_frames = 0;
    int fps_value = 0;

    while (!glfwWindowShouldClose(win_)) {
        double now = glfwGetTime();
        float dt = (float)(now - last);
        last = now;
        if (dt > 0.1f) dt = 0.1f;

        glfwPollEvents();
        backend_.input_queue().push(poll_input());

        // --- Snapshot ---
        PlayerSnapshot snap = backend_.latest_snapshot();
        cam_.position = glm::vec3(snap.px, snap.py, snap.pz);
        cam_.yaw      = snap.yaw;
        cam_.pitch    = snap.pitch;

        // --- Consome meshes (com orcamento) ---
        {
            int uploaded = 0;
            ChunkMeshUpdate up;
            while (uploaded < UPLOAD_BUDGET_PER_FRAME &&
                   backend_.mesh_queue().try_pop(up)) {
                chunk_renderer_.upload_mesh(up);
                shadow_map_.notify_chunk_changed(up.pos);
                ++uploaded;
            }
            ChunkUnload un;
            while (backend_.unload_queue().try_pop(un)) {
                chunk_renderer_.unload_chunk(un.pos);
                shadow_map_.notify_chunk_changed(un.pos);
            }
            HeightmapUpdate hm;
            while (backend_.heightmap_queue().try_pop(hm)) {
                heightmap_.update(hm);
            }
            BlockBrokenEvent ev;
            while (backend_.block_broken_queue().try_pop(ev)) {
                particles_.spawn_block_break(ev.x, ev.y, ev.z, ev.block);
            }
        }
        particles_.update(dt);

        // Direcao do sol quantizada e cores provisorias de dia/noite (Catmull-Rom entra na semana 3).
        int sun_step = 0;
        glm::vec3 sun_dir = compute_sun_dir(snap.time_of_day,
                                            cfg_.shadow_sun_steps,
                                            cfg_.sun_orbit_tilt_deg,
                                            sun_step);
        const float elev = std::clamp(sun_dir.y, -1.0f, 1.0f);
        const float day_k = std::clamp((elev + 0.12f) / 0.55f, 0.0f, 1.0f);

        const glm::vec3 cur_zenith = glm::mix(glm::vec3(0.020f, 0.027f, 0.102f),
                                              zenith, day_k);
        const glm::vec3 cur_horizon = glm::mix(glm::vec3(0.043f, 0.063f, 0.188f),
                                               horizon, day_k);
        const glm::vec3 sun_color = (sun_dir.y > 0.0f)
            ? glm::mix(glm::vec3(1.00f, 0.55f, 0.30f) * 0.6f,
                       glm::vec3(1.00f, 0.96f, 0.88f) * 1.0f,
                       std::clamp(sun_dir.y / 0.5f, 0.0f, 1.0f))
            : glm::vec3(0.0f);
        const glm::vec3 ambient_color = glm::mix(glm::vec3(0.169f, 0.227f, 0.478f) * 0.28f,
                                                 glm::vec3(0.624f, 0.769f, 1.000f) * 0.60f,
                                                 day_k);

        // --- Render ---
        int fb_w = 0, fb_h = 0;
        glfwGetFramebufferSize(win_, &fb_w, &fb_h);

        // Passe de sombra (so quando ocorre algum evento da secao 5.5).
        if (shadows_enabled_ &&
            shadow_map_.needs_redraw(cam_.position, sun_step, sun_dir)) {
            shadow_map_.begin_pass(cam_.position, sun_step, sun_dir);
            chunk_renderer_.draw_shadow_pass(shadow_map_);
            shadow_map_.end_pass(fb_w, fb_h);
        }

        glViewport(0, 0, fb_w, fb_h);

        glClearColor(cur_horizon.x, cur_horizon.y, cur_horizon.z, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        float aspect = (fb_h > 0) ? (float)fb_w / (float)fb_h : 1.0f;
        glm::mat4 proj = cam_.projection(aspect);
        glm::mat4 view = cam_.view();

        glm::mat4 view_no_translate = glm::mat4(glm::mat3(view));
        sky_.draw(proj * view_no_translate, cur_zenith, cur_horizon);

        // Semana 3 traz ciclo_dia.json com fog completo; aqui mantemos fog suave na borda.
        const float fog_start = 1e9f;
        const float fog_end   = 1e9f + 1.0f;

        LightingParams lp{};
        lp.sun_dir          = sun_dir;
        lp.sun_color        = sun_color;
        lp.ambient_color    = ambient_color;
        lp.ambient_min      = cfg_.ambient_min;
        lp.fog_start        = fog_start;
        lp.fog_end          = fog_end;
        lp.fog_color        = cur_horizon;
        lp.shading          = cfg_.face_shading;
        lp.pixel_lock         = pixel_lock_;
        lp.texels_per_block   = cfg_.texels_per_block;
        lp.heightmap_tex      = heightmap_.texture();
        lp.heightmap_size     = heightmap_.size_texels();
        lp.shadows_enabled    = shadows_enabled_;
        lp.shadow_tex         = shadow_map_.depth_tex();
        lp.light_vp           = shadow_map_.light_vp();
        lp.shadow_center      = shadow_map_.shadow_center();
        lp.shadow_half_extent = shadow_map_.half_extent();
        lp.shadow_bias        = shadow_map_.texel_world();

        chunk_renderer_.draw(view, proj, cam_.position, lp);
        
        particles_.draw(view, proj, cam_.position, chunk_renderer_.atlas_tex(), lp);

        if (snap.has_target) {
            outline_.draw(glm::mat4(glm::mat3(view)), proj, cam_.position,
                          snap.target_x, snap.target_y, snap.target_z);
        }

        hud_.draw_crosshair(fb_w, fb_h);

        if (hud_.visible) {
            char text[512];
            const char* sel_name = block_info(snap.selected_block).name;
            if (snap.has_target) {
                std::snprintf(text, sizeof(text),
                    "FPS: %d\nPos: %.1f %.1f %.1f\nYaw: %.1f  Pitch: %.1f\n"
                    "Chunk: %d %d %d  Loaded: %d\n"
                    "Drawn: %d  (transp: %d)\n"
                    "Time: %.2f  Bloco: %s (%u)\n"
                    "Alvo: %d %d %d (face %d)\n"
                    "Sombras[F5]: %s (redraws: %d)  PixelLock[F6]: %s\n"
                    "[F3] HUD  [1-9] Bloco  [[]/[]] Tempo  [ESC] Sair",
                    fps_value, snap.px, snap.py, snap.pz, snap.yaw, snap.pitch,
                    snap.chunk_x, snap.chunk_y, snap.chunk_z, snap.chunks_loaded,
                    chunk_renderer_.last_frame_drawn(),
                    chunk_renderer_.last_frame_drawn_transparent(),
                    snap.time_of_day, sel_name, (unsigned)snap.selected_block,
                    snap.target_x, snap.target_y, snap.target_z, snap.target_face,
                    shadows_enabled_ ? "ON" : "OFF", shadow_map_.redraw_count(),
                    pixel_lock_ ? "ON" : "OFF");
            } else {
                std::snprintf(text, sizeof(text),
                    "FPS: %d\nPos: %.1f %.1f %.1f\nYaw: %.1f  Pitch: %.1f\n"
                    "Chunk: %d %d %d  Loaded: %d\n"
                    "Drawn: %d  (transp: %d)\n"
                    "Time: %.2f  Bloco: %s (%u)\n"
                    "Alvo: nenhum\n"
                    "Sombras[F5]: %s (redraws: %d)  PixelLock[F6]: %s\n"
                    "[F3] HUD  [1-9] Bloco  [[]/[]] Tempo  [ESC] Sair",
                    fps_value, snap.px, snap.py, snap.pz, snap.yaw, snap.pitch,
                    snap.chunk_x, snap.chunk_y, snap.chunk_z, snap.chunks_loaded,
                    chunk_renderer_.last_frame_drawn(),
                    chunk_renderer_.last_frame_drawn_transparent(),
                    snap.time_of_day, sel_name, (unsigned)snap.selected_block,
                    shadows_enabled_ ? "ON" : "OFF", shadow_map_.redraw_count(),
                    pixel_lock_ ? "ON" : "OFF");
            }
            hud_.draw(fb_w, fb_h, text);
        }

        glfwSwapBuffers(win_);

        fps_frames++;
        fps_timer += dt;
        if (fps_timer >= 0.5) {
            fps_value = (int)(fps_frames / fps_timer);
            fps_frames = 0;
            fps_timer = 0.0;
        }
    }
}

void ClientApp::shutdown() {
    backend_.stop();
    hud_.destroy();
    shadow_map_.destroy();
    heightmap_.destroy();
    outline_.destroy();
    chunk_renderer_.destroy();
    sky_.destroy();
    particles_.destroy();
    if (win_) {
        window_destroy(win_);
        win_ = nullptr;
    }
}
