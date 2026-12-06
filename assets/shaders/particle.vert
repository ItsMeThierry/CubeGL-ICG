#version 330 core

layout(location = 0) in vec2  a_quad;      // [-0.5, 0.5]
layout(location = 1) in vec3  a_pos_rel;   // posicao da particula relativa a camera
layout(location = 2) in float a_size;      // tamanho no mundo
layout(location = 3) in vec4  a_uv_rect;   // (u0, v0, u_size, v_size)
layout(location = 4) in float a_layer;     // camada do GL_TEXTURE_2D_ARRAY
layout(location = 5) in float a_emissive;  // 1.0 para blocos emissivos

uniform mat4 u_view_rot;
uniform mat4 u_proj;
uniform vec3 u_cam_right;
uniform vec3 u_cam_up;

out vec2  v_uv;
out float v_layer;
out float v_emissive;

void main() {
    vec3 world_rel = a_pos_rel + (u_cam_right * a_quad.x + u_cam_up * a_quad.y) * a_size;
    gl_Position = u_proj * u_view_rot * vec4(world_rel, 1.0);

    vec2 quad_uv = a_quad + vec2(0.5);
    v_uv         = a_uv_rect.xy + quad_uv * a_uv_rect.zw;
    v_layer      = a_layer;
    v_emissive   = a_emissive;
}
