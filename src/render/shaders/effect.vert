#version 440

// Rectángulo completo de una pasada de efecto.

layout(location = 0) in vec2 position;
layout(location = 1) in vec2 texcoord;
layout(location = 0) out vec2 vTexcoord;

// Mismo bloque que los sombreadores de efectos.
layout(std140, binding = 0) uniform buf {
    mat4 mvp;
    vec4 info;
    vec4 size;
    vec4 p;
    vec4 c0;
    vec4 c1;
} ubuf;

void main()
{
    vTexcoord = texcoord;
    gl_Position = ubuf.mvp * vec4(position, 0.0, 1.0);
}
