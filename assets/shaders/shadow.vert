#version 330 core

layout(location = 0) in ivec3 a_pos;

uniform mat4 u_light_vp;
uniform vec3 u_chunk_rel;

void main() {
    gl_Position = u_light_vp * vec4(u_chunk_rel + vec3(a_pos), 1.0);
}
