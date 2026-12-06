#version 330 core

layout(location = 0) in ivec3 a_pos;
layout(location = 1) in int   a_face_uv;

uniform mat4 u_light_vp;
uniform vec3 u_chunk_rel;

void main() {
    if (((a_face_uv >> 7) & 1) != 0) {
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        return;
    }
    gl_Position = u_light_vp * vec4(u_chunk_rel + vec3(a_pos), 1.0);
}
