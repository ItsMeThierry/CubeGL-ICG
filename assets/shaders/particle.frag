#version 330 core

in vec2  v_uv;
in float v_layer;
in float v_emissive;

uniform sampler2DArray u_atlas;
uniform vec3 u_light_color;

out vec4 frag_color;

void main() {
    vec4 tex = texture(u_atlas, vec3(v_uv, v_layer));
    if (tex.a < 0.05) discard;

    vec3 rgb = (v_emissive > 0.5) ? tex.rgb : (tex.rgb * u_light_color);
    frag_color = vec4(rgb, tex.a);
}
