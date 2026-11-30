#version 440

// Efectos de estilo (core::FxType, de Pixelate a CinemaBars). Color premultiplicado.

layout(location = 0) in vec2 vTexcoord;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 mvp;
    vec4 info; // x tipo de efecto, y tiempo (s), z relación de aspecto
    vec4 size; // z, w tamaño de un píxel de la salida
    vec4 p;
    vec4 c0;
    vec4 c1;
} ubuf;

layout(binding = 1) uniform sampler2D tex;
layout(binding = 2) uniform sampler2D original;

const vec3 kLuma = vec3(0.2126, 0.7152, 0.0722);

float luma(vec3 c) { return dot(c, kLuma); }
float lightAt(vec2 uv) { return luma(texture(tex, uv).rgb); }

// Gradiente de Sobel del brillo con muestras separadas `d`.
vec2 sobel(vec2 uv, vec2 d)
{
    float tl = lightAt(uv + vec2(-d.x, -d.y)), t = lightAt(uv + vec2(0.0, -d.y)), tr = lightAt(uv + vec2(d.x, -d.y));
    float l = lightAt(uv + vec2(-d.x, 0.0)), r = lightAt(uv + vec2(d.x, 0.0));
    float bl = lightAt(uv + vec2(-d.x, d.y)), b = lightAt(uv + vec2(0.0, d.y)), br = lightAt(uv + vec2(d.x, d.y));
    return vec2(tr + 2.0 * r + br - tl - 2.0 * l - bl, bl + 2.0 * b + br - tl - 2.0 * t - tr);
}

void main()
{
    vec2 uv = vTexcoord;
    vec4 source = texture(tex, uv);
    int type = int(ubuf.info.x + 0.5);
    float aspect = ubuf.info.z;
    // Un trazo: un píxel a 720 líneas, proporcional en imágenes más grandes.
    vec2 stroke = max(ubuf.size.zw, vec2(1.0 / (720.0 * aspect), 1.0 / 720.0));
    vec4 result = source;

    if (type == 25) { // mosaico
        float h = max(ubuf.size.w, 0.004 + 0.12 * ubuf.p.x / 100.0);
        vec2 block = vec2(h / aspect, h);
        vec2 cell = (floor((uv - 0.5) / block) + 0.5) * block + 0.5;
        vec2 q = 0.25 * block;
        result = 0.25 * (texture(tex, cell + vec2(-q.x, -q.y)) + texture(tex, cell + vec2(q.x, -q.y))
                         + texture(tex, cell + vec2(-q.x, q.y)) + texture(tex, cell + vec2(q.x, q.y)));
    } else if (type == 26) { // trama de puntos, girada 45°
        float h = 0.006 + 0.05 * ubuf.p.x / 100.0;
        mat2 turn = mat2(0.70710678, 0.70710678, -0.70710678, 0.70710678);
        vec2 q = turn * (uv * vec2(aspect, 1.0)) / h;
        vec2 middle = (floor(q) + 0.5);
        mat2 back = mat2(0.70710678, -0.70710678, 0.70710678, 0.70710678);
        vec2 at = (back * (middle * h)) / vec2(aspect, 1.0);
        vec4 c = texture(tex, at);
        float dark = 1.0 - luma(c.rgb / max(c.a, 1e-5));
        float radius = 0.72 * sqrt(clamp(dark, 0.0, 1.0));
        float edge = max(0.05, ubuf.size.w / h);
        float dot_ = 1.0 - smoothstep(radius - edge, radius + edge, length(q - middle));
        vec3 paper = mix(vec3(0.97), 0.85 * c.rgb / max(c.a, 1e-5), dot_);
        result = vec4(mix(source.rgb, paper * source.a, ubuf.p.y / 100.0), source.a);
    } else if (type == 27) { // bordes de neón
        float edge = clamp(length(sobel(uv, 1.5 * stroke)) * (0.4 + 2.2 * ubuf.p.x / 100.0), 0.0, 1.0);
        vec3 neon = ubuf.c0.rgb * edge + 0.08 * source.rgb;
        result = vec4(min(neon, vec3(1.0)) * source.a, source.a);
    } else if (type == 28) { // boceto a lápiz
        float edge = length(sobel(uv, stroke)) * (0.5 + 2.5 * ubuf.p.y / 100.0);
        float shade = luma(source.rgb);
        float paper = clamp(1.0 - edge, 0.0, 1.0) * (0.82 + 0.18 * shade);
        result = vec4(mix(source.rgb, vec3(paper) * source.a, ubuf.p.x / 100.0), source.a);
    } else if (type == 29) { // relieve
        float a = radians(ubuf.p.y);
        vec2 d = vec2(cos(a), -sin(a)) * 1.5 * stroke;
        float v = 0.5 + 2.0 * (lightAt(uv + d) - lightAt(uv - d));
        result = vec4(mix(source.rgb, vec3(clamp(v, 0.0, 1.0)) * source.a, ubuf.p.x / 100.0), source.a);
    } else if (type == 30) { // dibujo animado: tonos planos y contornos
        vec2 d = 1.5 * stroke;
        vec4 smooth_ = 0.2 * (source + texture(tex, uv + vec2(d.x, d.y)) + texture(tex, uv + vec2(-d.x, d.y))
                              + texture(tex, uv + vec2(d.x, -d.y)) + texture(tex, uv + vec2(-d.x, -d.y)));
        vec3 c = smooth_.rgb / max(smooth_.a, 1e-5);
        float l = luma(c);
        float n = max(1.0, floor(ubuf.p.x + 0.5) - 1.0);
        float stepped = floor(l * n + 0.5) / n;
        c = clamp(c * (stepped / max(l, 0.04)), 0.0, 1.0);
        c = clamp(mix(vec3(luma(c)), c, 1.25), 0.0, 1.0);
        float edge = smoothstep(0.35, 0.8, length(sobel(uv, 1.2 * stroke))) * ubuf.p.y / 100.0;
        result = vec4(c * (1.0 - edge) * source.a, source.a);
    } else if (type == 31) { // óleo (Kuwahara): la media del cuadrante más uniforme
        float radius = 0.002 + 0.016 * ubuf.p.x / 100.0;
        vec2 d = vec2(radius / aspect, radius) / 4.0;
        vec3 best = source.rgb;
        float bestVariance = 1e9;
        for (int q = 0; q < 4; ++q) {
            vec2 dir = vec2(q == 0 || q == 2 ? -1.0 : 1.0, q < 2 ? -1.0 : 1.0);
            vec3 sum = vec3(0.0), squares = vec3(0.0);
            for (int y = 0; y < 5; ++y) {
                for (int x = 0; x < 5; ++x) {
                    vec3 c = texture(tex, uv + dir * vec2(float(x), float(y)) * d).rgb;
                    sum += c;
                    squares += c * c;
                }
            }
            vec3 mean = sum / 25.0;
            float variance = dot(abs(squares / 25.0 - mean * mean), vec3(1.0));
            if (variance < bestVariance) {
                bestVariance = variance;
                best = mean;
            }
        }
        result = vec4(best, source.a);
    } else if (type == 32) { // espejo
        bool vertical = ubuf.p.x > 0.5, invert = ubuf.p.y > 0.5;
        float axis = ubuf.p.z / 100.0;
        float c = vertical ? uv.y : uv.x;
        if (invert ? c < axis : c > axis)
            c = 2.0 * axis - c;
        result = texture(tex, vertical ? vec2(uv.x, c) : vec2(c, uv.y));
    } else if (type == 33) { // caleidoscopio
        vec2 d = (uv - 0.5) * vec2(aspect, 1.0);
        float sector = 6.2831853 / max(1.0, floor(ubuf.p.x + 0.5));
        float turn = radians(ubuf.p.y);
        float a = mod(atan(d.y, d.x) - turn, sector);
        a = abs(a - 0.5 * sector) + turn;
        vec2 q = 0.5 + vec2(cos(a), sin(a)) * length(d) / vec2(aspect, 1.0);
        q = 1.0 - abs(1.0 - mod(q, 2.0)); // fuera de la imagen, reflejada
        result = texture(tex, q);
    } else if (type == 34) { // multipantalla
        float n = floor(ubuf.p.x + 0.5);
        result = texture(tex, fract(uv * n));
    } else if (type == 35) { // barras de cine
        float ratio = ubuf.p.x;
        float visibleH = min(1.0, aspect / ratio), visibleW = min(1.0, ratio / aspect);
        bool outside = abs(uv.y - 0.5) > 0.5 * visibleH || abs(uv.x - 0.5) > 0.5 * visibleW;
        if (outside)
            result = mix(source, vec4(ubuf.c0.rgb, 1.0), ubuf.p.y / 100.0);
    }

    fragColor = result;
}
