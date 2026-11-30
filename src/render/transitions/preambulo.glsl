#version 440

// Envoltorio de las transiciones de gl-transitions: define lo que esperan (progress, ratio,
// getFromColor, getToColor) sobre las imágenes de los dos clips. Sus coordenadas tienen el origen
// abajo a la izquierda; las texturas, la fila 0 arriba.

layout(location = 0) in vec2 vTexcoord;
layout(location = 0) out vec4 movixColor;

// Mismo bloque que los efectos (ver effect.vert).
layout(std140, binding = 0) uniform buf {
    mat4 mvp;
    vec4 info; // x avance (0..1), y relación de aspecto
    vec4 size;
    vec4 p;
    vec4 c0;
    vec4 c1;
} ubuf;

layout(binding = 1) uniform sampler2D movixFrom; // clip saliente
layout(binding = 2) uniform sampler2D movixTo;   // clip entrante

float progress;
float ratio;

vec4 getFromColor(vec2 uv) { return texture(movixFrom, vec2(uv.x, 1.0 - uv.y)); }
vec4 getToColor(vec2 uv) { return texture(movixTo, vec2(uv.x, 1.0 - uv.y)); }
