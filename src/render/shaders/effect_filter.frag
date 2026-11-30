#version 440

// Filtros de vecindad: desenfoques, nitidez, resplandor. Las imágenes van con el color
// premultiplicado por el alfa. Operaciones en el orden de render::FxFilter.

layout(location = 0) in vec2 vTexcoord;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 mvp;
    vec4 info; // x operación, y tiempo (s), z relación de aspecto
    vec4 size; // x, y tamaño de un píxel de la entrada; z, w, de la salida (en coordenadas de textura)
    vec4 p;
    vec4 c0;
    vec4 c1;
} ubuf;

layout(binding = 1) uniform sampler2D tex;      // salida de la pasada anterior
layout(binding = 2) uniform sampler2D original; // imagen que entró al efecto

const vec3 kLuma = vec3(0.2126, 0.7152, 0.0722);

vec4 screenOver(vec4 a, vec4 b)
{
    return a + b - a * b;
}

void main()
{
    vec2 uv = vTexcoord;
    int op = int(ubuf.info.x + 0.5);
    vec4 center = texture(tex, uv);

    if (op == 0) { // reducir: media de cuatro muestras
        vec2 d = 0.5 * ubuf.size.xy;
        fragColor = 0.25 * (texture(tex, uv + vec2(-d.x, -d.y)) + texture(tex, uv + vec2(d.x, -d.y))
                            + texture(tex, uv + vec2(-d.x, d.y)) + texture(tex, uv + vec2(d.x, d.y)));
    } else if (op == 1) { // gaussiano en una dirección
        vec2 delta = ubuf.p.xy * ubuf.size.zw;
        float sigma = ubuf.p.w;
        int taps = int(ubuf.p.z + 0.5);
        vec4 sum = center;
        float weights = 1.0;
        for (int i = 1; i <= 24; ++i) {
            if (i > taps)
                break;
            float w = exp(-float(i * i) / (2.0 * sigma * sigma));
            sum += w * (texture(tex, uv + delta * float(i)) + texture(tex, uv - delta * float(i)));
            weights += 2.0 * w;
        }
        fragColor = sum / weights;
    } else if (op == 2) { // barrido en línea recta
        vec4 sum = vec4(0.0);
        for (int i = 0; i < 65; ++i)
            sum += texture(tex, uv + ubuf.p.xy * (float(i) / 64.0 - 0.5));
        fragColor = sum / 65.0;
    } else if (op == 3) { // barrido hacia el centro (zoom)
        vec2 d = uv - ubuf.p.yz;
        vec4 sum = vec4(0.0);
        for (int i = 0; i < 65; ++i)
            sum += texture(tex, ubuf.p.yz + d * (1.0 - ubuf.p.x * float(i) / 64.0));
        fragColor = sum / 65.0;
    } else if (op == 4) { // barrido en arco (giro)
        float aspect = ubuf.p.w;
        vec2 d = (uv - ubuf.p.yz) * vec2(aspect, 1.0);
        vec4 sum = vec4(0.0);
        for (int i = 0; i < 65; ++i) {
            float a = ubuf.p.x * (float(i) / 64.0 - 0.5);
            vec2 r = vec2(cos(a) * d.x - sin(a) * d.y, sin(a) * d.x + cos(a) * d.y);
            sum += texture(tex, ubuf.p.yz + r / vec2(aspect, 1.0));
        }
        fragColor = sum / 65.0;
    } else if (op == 5) { // nitidez: máscara de enfoque
        vec2 d = ubuf.p.y * ubuf.size.zw;
        vec4 around = 0.25 * (texture(tex, uv + vec2(d.x, 0.0)) + texture(tex, uv - vec2(d.x, 0.0))
                              + texture(tex, uv + vec2(0.0, d.y)) + texture(tex, uv - vec2(0.0, d.y)));
        vec3 rgb = center.rgb + ubuf.p.x * (center.rgb - around.rgb);
        fragColor = vec4(clamp(rgb, vec3(0.0), vec3(center.a)), center.a);
    } else if (op == 6) { // luces por encima del umbral
        vec2 d = 0.5 * ubuf.size.xy;
        vec4 c = 0.25 * (texture(tex, uv + vec2(-d.x, -d.y)) + texture(tex, uv + vec2(d.x, -d.y))
                         + texture(tex, uv + vec2(-d.x, d.y)) + texture(tex, uv + vec2(d.x, d.y)));
        float light = dot(c.rgb, kLuma);
        fragColor = c * smoothstep(ubuf.p.x, ubuf.p.x + 0.2, light);
    } else {
        vec4 base = texture(original, uv);
        if (op == 7) { // resplandor: se suma en trama
            vec4 glow = clamp(center * ubuf.p.x, 0.0, 1.0);
            fragColor = screenOver(base, glow);
        } else if (op == 8) { // enfoque suave
            fragColor = mix(base, screenOver(base, center * 0.6), ubuf.p.x);
        } else { // maqueta: nítido en una franja horizontal
            float half_ = 0.5 * ubuf.p.y;
            float m = smoothstep(half_, half_ + 0.22, abs(uv.y - ubuf.p.x));
            fragColor = mix(base, center, m);
        }
    }
}
