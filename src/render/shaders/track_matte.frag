#version 440

// Mate de pista: recorta `content` con el alfa o la luminancia de `matte` (las dos, con el color
// premultiplicado y del tamaño del lienzo).

layout(location = 0) in vec2 vTexcoord;
layout(location = 0) out vec4 fragColor;

// Mismo bloque que effect.vert; info.x = tipo de mate (core::TrackMatte).
layout(std140, binding = 0) uniform buf {
    mat4 mvp;
    vec4 info;
    vec4 size;
    vec4 p;
    vec4 c0;
    vec4 c1;
} ubuf;

layout(binding = 1) uniform sampler2D content;
layout(binding = 2) uniform sampler2D matte;

void main()
{
    vec4 c = texture(content, vTexcoord);
    vec4 m = texture(matte, vTexcoord);
    int mode = int(ubuf.info.x + 0.5); // 1 alfa, 2 alfa invertido, 3 luma, 4 luma invertida
    // La luminancia del color premultiplicado: donde el mate es transparente cuenta como negro.
    float a = clamp(mode >= 3 ? dot(m.rgb, vec3(0.2126, 0.7152, 0.0722)) : m.a, 0.0, 1.0);
    if (mode == 2 || mode == 4)
        a = 1.0 - a;
    fragColor = c * a; // premultiplicado: color y alfa a la vez
}
