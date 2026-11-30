#version 440

// Efectos de color y de luz (core::FxType, de BlackWhite a Strobe).

layout(location = 0) in vec2 vTexcoord;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 mvp;
    vec4 info; // x tipo de efecto, y tiempo (s), z relación de aspecto
    vec4 size;
    vec4 p;    // parámetros numéricos, en el orden del catálogo
    vec4 c0;   // primer color del efecto
    vec4 c1;   // segundo color
} ubuf;

layout(binding = 1) uniform sampler2D tex;
layout(binding = 2) uniform sampler2D original;

const vec3 kLuma = vec3(0.2126, 0.7152, 0.0722);

float luma(vec3 c) { return dot(c, kLuma); }
vec3 screenBlend(vec3 a, vec3 b) { return a + b - a * b; }

// Tono (0..1), saturación y valor.
vec3 rgbToHsv(vec3 c)
{
    float hi = max(c.r, max(c.g, c.b)), lo = min(c.r, min(c.g, c.b)), d = hi - lo;
    float h = 0.0;
    if (d > 1e-5) {
        if (hi == c.r)
            h = (c.g - c.b) / d;
        else if (hi == c.g)
            h = 2.0 + (c.b - c.r) / d;
        else
            h = 4.0 + (c.r - c.g) / d;
        h = fract(h / 6.0);
    }
    return vec3(h, hi > 1e-5 ? d / hi : 0.0, hi);
}

void main()
{
    vec2 uv = vTexcoord;
    vec4 source = texture(tex, uv);
    float alpha = source.a;
    vec3 rgb = source.rgb / max(alpha, 1e-5);
    int type = int(ubuf.info.x + 0.5);
    float time = ubuf.info.y;
    float aspect = ubuf.info.z;
    float l = luma(rgb);
    float k = ubuf.p.x / 100.0; // intensidad en la mayoría

    if (type == 6) { // blanco y negro
        rgb = mix(rgb, vec3(l), k);
    } else if (type == 7) { // sepia
        vec3 s = vec3(dot(rgb, vec3(0.393, 0.769, 0.189)), dot(rgb, vec3(0.349, 0.686, 0.168)), dot(rgb, vec3(0.272, 0.534, 0.131)));
        rgb = mix(rgb, s, k);
    } else if (type == 8) { // negativo
        rgb = mix(rgb, 1.0 - rgb, k);
    } else if (type == 9) { // teñir
        vec3 t = l < 0.5 ? 2.0 * l * ubuf.c0.rgb : 1.0 - 2.0 * (1.0 - l) * (1.0 - ubuf.c0.rgb);
        rgb = mix(rgb, t, k);
    } else if (type == 10) { // duotono
        rgb = mix(rgb, mix(ubuf.c0.rgb, ubuf.c1.rgb, l), k);
    } else if (type == 11) { // turquesa en las sombras y naranja en las luces
        vec3 shift = mix(vec3(-0.13, 0.03, 0.12), vec3(0.14, 0.01, -0.13), smoothstep(0.2, 0.75, l));
        vec3 graded = clamp((rgb - 0.5) * 1.08 + 0.5 + shift, 0.0, 1.0);
        rgb = mix(rgb, graded, k);
    } else if (type == 12) { // vintage: negros elevados, cálido y apagado
        vec3 v = mix(vec3(l), rgb, 0.7) * vec3(0.92, 0.84, 0.70) + vec3(0.11, 0.08, 0.07);
        vec2 d = uv - 0.5;
        v *= 1.0 - 0.5 * dot(d, d);
        rgb = mix(rgb, v, k);
    } else if (type == 13) { // sin blanqueo: contraste alto y poco color
        vec3 g = vec3(l);
        vec3 o = vec3(l < 0.5 ? 1.0 : 0.0) * (2.0 * rgb * g) + vec3(l < 0.5 ? 0.0 : 1.0) * (1.0 - 2.0 * (1.0 - rgb) * (1.0 - g));
        rgb = mix(rgb, o, k);
    } else if (type == 14) { // aislar un color
        vec3 hsv = rgbToHsv(rgb);
        vec3 key = rgbToHsv(ubuf.c0.rgb);
        float distance_ = abs(fract(hsv.x - key.x + 0.5) - 0.5);
        float tolerance = 0.01 + 0.24 * ubuf.p.x / 100.0;
        float keep = (1.0 - smoothstep(tolerance, tolerance + 0.04, distance_)) * smoothstep(0.08, 0.2, hsv.y);
        rgb = mix(rgb, mix(vec3(l), rgb, keep), ubuf.p.y / 100.0);
    } else if (type == 15) { // girar tonos alrededor del eje gris
        float a = radians(ubuf.p.x);
        float c = cos(a), s = sin(a) / sqrt(3.0);
        vec3 axis = vec3(1.0 / 3.0);
        rgb = clamp(rgb * c + vec3(rgb.b - rgb.g, rgb.r - rgb.b, rgb.g - rgb.r) * s + axis * dot(rgb, vec3(1.0)) * (1.0 - c),
                    0.0, 1.0);
    } else if (type == 16) { // posterizar
        float n = max(1.0, floor(ubuf.p.x + 0.5) - 1.0);
        rgb = floor(rgb * n + 0.5) / n;
    } else if (type == 17) { // umbral
        float level = ubuf.p.x / 100.0, soft = 0.002 + 0.25 * ubuf.p.y / 100.0;
        rgb = vec3(smoothstep(level - soft, level + soft, l));
    } else if (type == 18) { // viñeta
        vec2 d = (uv - 0.5) * vec2(aspect, 1.0);
        float r = length(d) / length(vec2(aspect, 1.0) * 0.5); // 0 en el centro, 1 en las esquinas
        float inner = ubuf.p.y / 100.0, soft = 0.02 + 0.7 * ubuf.p.z / 100.0;
        rgb *= 1.0 - k * smoothstep(inner - 0.5 * soft, inner + 0.5 * soft, r);
    } else if (type == 21) { // fuga de luz: manchas cálidas que se pasean
        float t = time * ubuf.p.y / 100.0 * 1.5;
        vec2 a = vec2(0.05 + 0.20 * sin(t * 0.7), 0.35 + 0.30 * sin(t * 0.9 + 1.0));
        vec2 b = vec2(0.95 + 0.15 * sin(t * 0.5 + 2.0), 0.70 + 0.25 * sin(t * 0.6 + 4.0));
        vec2 da = (uv - a) * vec2(aspect, 1.0), db = (uv - b) * vec2(aspect, 1.0);
        float glow = exp(-dot(da, da) * 3.0) + 0.7 * exp(-dot(db, db) * 5.0);
        rgb = screenBlend(rgb, clamp(ubuf.c0.rgb * glow * k, 0.0, 1.0));
    } else if (type == 22) { // destello de lente
        vec2 light = vec2(ubuf.p.y, ubuf.p.z) / 100.0;
        vec2 d = (uv - light) * vec2(aspect, 1.0);
        vec3 flare = vec3(1.0, 0.93, 0.8) * (exp(-dot(d, d) * 90.0) + 0.35 * exp(-dot(d, d) * 8.0));
        flare += vec3(0.5, 0.7, 1.0) * 0.5 * exp(-abs(d.y) * 90.0) * exp(-abs(d.x) * 2.2); // raya horizontal
        vec2 axis = vec2(0.5) - light; // reflejos en la línea que pasa por el centro
        for (int i = 0; i < 4; ++i) {
            float at = 0.55 + 0.42 * float(i);
            vec2 g = (uv - (light + axis * at * 1.4)) * vec2(aspect, 1.0);
            float radius = 0.025 + 0.022 * float(i);
            float ring = 1.0 - smoothstep(radius * 0.75, radius, length(g));
            flare += ring * 0.16 * vec3(0.5 + 0.17 * float(i), 0.75, 1.0 - 0.18 * float(i));
        }
        rgb = screenBlend(rgb, clamp(flare * k, 0.0, 1.0));
    } else if (type == 23) { // foco
        vec2 d = (uv - ubuf.p.xy / 100.0) * vec2(aspect, 1.0);
        float radius = 0.04 + 0.8 * ubuf.p.z / 100.0;
        rgb *= 1.0 - ubuf.p.w / 100.0 * smoothstep(0.65 * radius, 1.25 * radius, length(d));
    } else if (type == 24) { // luz intermitente
        float flash = pow(max(0.0, cos(6.2831853 * ubuf.p.y * time)), 12.0);
        rgb = mix(rgb, vec3(1.0), k * flash);
    }

    fragColor = vec4(clamp(rgb, 0.0, 1.0) * alpha, alpha);
}
