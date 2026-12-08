#version 330 core

in vec2  v_uv;
in float v_layer;
flat in int v_face;
in vec3  v_world_rel;
in vec3  v_local_pos;

uniform sampler2DArray  u_atlas;
uniform sampler2DShadow u_shadow;
uniform usampler2D      u_heightmap;
uniform int             u_heightmap_size;

uniform int   u_shadows_enabled;
uniform mat4  u_light_vp;
uniform vec3  u_shadow_center;
uniform float u_shadow_half_extent;
uniform float u_shadow_bias;

uniform vec3  u_chunk_origin;
uniform vec3  u_sun_dir;
uniform vec3  u_sun_color;
uniform vec3  u_ambient_color;
uniform float u_ambient_min;

uniform float u_fog_start;
uniform float u_fog_end;
uniform vec3  u_fog_color;

// Ordem de face_index: 0=topo, 1=base, 2=leste, 3=oeste, 4=sul, 5=norte
uniform float u_face_shading[6];
uniform float u_emissive[256];
uniform int   u_water_layer;
uniform int   u_glass_layer;
uniform int   u_ice_layer;

uniform int   u_pixel_lock;
uniform float u_texels_per_block;

const int MAX_CHUNK_LIGHTS = 16;
uniform int   u_light_count;
uniform vec3  u_light_pos[MAX_CHUNK_LIGHTS];
uniform vec3  u_light_color[MAX_CHUNK_LIGHTS];
uniform float u_lantern_radius;
uniform float u_lantern_intensity;

out vec4 frag_color;

const vec3 FACE_NORMALS[6] = vec3[6](
    vec3( 0.0,  1.0,  0.0), // 0: TOPO  (+Y)
    vec3( 0.0, -1.0,  0.0), // 1: BASE  (-Y)
    vec3( 1.0,  0.0,  0.0), // 2: LESTE (+X)
    vec3(-1.0,  0.0,  0.0), // 3: OESTE (-X)
    vec3( 0.0,  0.0,  1.0), // 4: SUL   (+Z)
    vec3( 0.0,  0.0, -1.0)  // 5: NORTE (-Z)
);

// Snap por texel em coordenadas locais do chunk (0..32) para preservar precisao
// longe da origem do mundo (secao 5.4).
vec3 snap_texel_local(vec3 p, vec3 N, float T) {
    vec3 tang = vec3(1.0) - abs(N);
    vec3 q    = p - N * 0.001;
    vec3 c    = (floor(q * T) + 0.5) / T;
    return mix(p, c, tang) + N * (0.5 / T);
}

// Termo especular de Blinn-Phong com protecao contra vetor meio nulo.
float blinn_phong(vec3 N, vec3 L, vec3 V, float shininess) {
    vec3  H   = L + V;
    float len = length(H);
    if (len <= 1e-5) return 0.0;
    return pow(max(dot(N, H / len), 0.0), shininess);
}

void main() {
    vec4 tex = texture(u_atlas, vec3(v_uv, v_layer));
#ifdef ALPHA_TEST
    if (tex.a < 0.5) discard;
#endif

    float dist = length(v_world_rel.xz);
    float fog  = clamp((dist - u_fog_start) / max(u_fog_end - u_fog_start, 0.0001),
                       0.0, 1.0);

    int layer_idx = clamp(int(v_layer + 0.5), 0, 255);
    float emissive = clamp(u_emissive[layer_idx], 0.0, 1.0);
    if (emissive >= 0.99) {
        // Lanternas sao totalmente claras: ignoram ambiente, sol, sombras e luzes.
        vec3 emissive_color = mix(tex.rgb, u_fog_color, fog);
        frag_color = vec4(emissive_color, tex.a);
        return;
    }

    bool  is_water = (layer_idx == u_water_layer);
    bool  is_glass = (layer_idx == u_glass_layer);
    bool  is_ice   = (layer_idx == u_ice_layer);
    bool  is_cross = (v_face == 6);
    int   face_idx = is_cross ? 0 : clamp(v_face, 0, 5);
    vec3  geom_N   = FACE_NORMALS[face_idx];
    float T        = max(u_texels_per_block, 1.0);

    vec3 local_ps;
    if (is_cross) {
        local_ps = (u_pixel_lock != 0)
                   ? (floor(v_local_pos * T) + 0.5) / T
                   : v_local_pos;
    } else {
        local_ps = (u_pixel_lock != 0)
                   ? snap_texel_local(v_local_pos, geom_N, T)
                   : (v_local_pos + geom_N * (0.5 / T));
    }
    vec3 ps = u_chunk_origin + local_ps;

    // A agua e sempre plana (N = +Y); outros blocos usam a normal da face.
    int  shade_face = is_water ? 0 : face_idx;
    vec3 N          = is_water ? vec3(0.0, 1.0, 0.0) : geom_N;

    // Visibilidade do ceu pela textura toroidal do heightmap (RF-14).
    float vis_sky = 1.0;
    if (u_heightmap_size > 0) {
        ivec2 hcoord = ivec2(floor(ps.x), floor(ps.z));
        hcoord = ((hcoord % u_heightmap_size) + u_heightmap_size) % u_heightmap_size;
        uint sky_h = texelFetch(u_heightmap, hcoord, 0).r;
        vis_sky = (ps.y >= float(sky_h) - 0.01) ? 1.0 : 0.0;
    }

    float ndotl = max(dot(N, u_sun_dir), 0.0);
    float sun_shadow = 1.0;
    if (u_shadows_enabled != 0) {
        if (u_sun_dir.y <= 0.0) {
            sun_shadow = 0.0;
        } else if (ndotl > 0.0) {
            vec3 rel_ps = (ps - u_shadow_center) + geom_N * u_shadow_bias;
            vec4 ls     = u_light_vp * vec4(rel_ps, 1.0);
            vec3 sc     = (ls.xyz / ls.w) * 0.5 + 0.5;

            vec2  edge_uv    = abs(sc.xy - 0.5) * 2.0;
            float fade_start = max((u_shadow_half_extent - 8.0) / max(u_shadow_half_extent, 1.0), 0.0);
            float fade       = 1.0 - smoothstep(fade_start, 1.0, max(edge_uv.x, edge_uv.y));

            if (fade > 0.0 && sc.z >= 0.0 && sc.z <= 1.0) {
                float sm = texture(u_shadow, sc);
                sun_shadow = mix(vis_sky, sm, fade);
            } else {
                sun_shadow = vis_sky;
            }
        }
    }

    float face_weight = u_face_shading[shade_face];
    vec3  ambient     = u_ambient_color * face_weight * mix(u_ambient_min, 1.0, vis_sky);
    vec3  sun         = u_sun_color * ndotl * sun_shadow;

    bool  is_specular = (is_water || is_glass || is_ice);
    vec3  V           = vec3(0.0, 1.0, 0.0);
    float shininess   = is_water ? 64.0 : (is_glass ? 96.0 : 48.0);
    float spec_str    = is_water ? 0.80 : (is_glass ? 0.90 : 0.65);
    if (is_specular) {
        // Direcao de visao pixel-locked (do texel para a camera).
        vec3  cam_to_frag = v_world_rel - v_local_pos + local_ps;
        float view_len    = length(cam_to_frag);
        if (view_len > 1e-5) {
            V = -cam_to_frag / view_len;
        }
    }

    // Luzes pontuais das lanternas do chunk (atenuacao com janela finita, secao 5.4).
    vec3 point_sum  = vec3(0.0);
    vec3 point_spec = vec3(0.0);
    int  lcount     = clamp(u_light_count, 0, MAX_CHUNK_LIGHTS);
    float inv_r     = 1.0 / max(u_lantern_radius, 0.001);
    for (int i = 0; i < lcount; ++i) {
        vec3  to_l = u_light_pos[i] - ps;
        float d    = length(to_l);
        if (d > 1e-5 && d < u_lantern_radius) {
            vec3  dir_l = to_l / d;
            float q     = clamp(1.0 - (d * inv_r) * (d * inv_r), 0.0, 1.0);
            float att   = q * q;
            float ndl_p = max(dot(N, dir_l), 0.0);
            vec3  l_col = u_light_color[i] * u_lantern_intensity * att;
            point_sum  += l_col * ndl_p;
            if (is_specular && ndl_p > 0.0) {
                point_spec += l_col * blinn_phong(N, dir_l, V, shininess) * spec_str;
            }
        }
    }

    vec3  light_total = ambient + sun + point_sum;
    vec3  lit_rgb     = mix(tex.rgb * light_total, tex.rgb, emissive);
    float out_alpha   = tex.a;

    if (is_specular) {
        // Brilho especular de Blinn-Phong (sol + lanternas).
        vec3 specular = point_spec;
        if (u_sun_dir.y > 0.0 && ndotl > 0.0) {
            vec3  L    = normalize(u_sun_dir);
            float spec = blinn_phong(N, L, V, shininess);
            specular  += u_sun_color * sun_shadow * spec * spec_str;
        }

        if (is_water) {
            // Fresnel (Schlick): aumenta reflexo do ceu e opacidade em angulos rasantes.
            const float F0 = 0.04;
            float ndotv    = clamp(abs(dot(N, V)), 0.0, 1.0);
            float fresnel  = F0 + (1.0 - F0) * pow(1.0 - ndotv, 5.0);

            lit_rgb   = mix(lit_rgb, u_fog_color, fresnel) + specular;
            out_alpha = clamp(mix(tex.a, 1.0, fresnel), 0.0, 1.0);
        } else {
            lit_rgb += specular;
        }

        float spec_alpha = clamp(max(specular.r, max(specular.g, specular.b)), 0.0, 1.0);
        out_alpha = max(out_alpha, spec_alpha);
    }

    vec3 color = mix(lit_rgb, u_fog_color, fog);

    frag_color = vec4(color, out_alpha);
}
