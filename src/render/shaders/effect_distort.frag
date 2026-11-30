#version 440

// Distorsiones y efectos retro (core::FxType, de Wave a OldFilm). Color premultiplicado. Los que se
// mueven dependen solo del tiempo dentro del clip: dan lo mismo en el visor y al exportar.

layout(location = 0) in vec2 vTexcoord;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 mvp;
    vec4 info; // x tipo de efecto, y tiempo (s), z relación de aspecto
    vec4 size;
    vec4 p;
    vec4 c0;
    vec4 c1;
} ubuf;

layout(binding = 1) uniform sampler2D tex;
layout(binding = 2) uniform sampler2D original;

const vec3 kLuma = vec3(0.2126, 0.7152, 0.0722);

// Números pseudoaleatorios estables (sin funciones trigonométricas, que varían entre GPU).
float hash(vec2 p)
{
    vec3 q = fract(vec3(p.xyx) * 0.1031);
    q += dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}
// Ruido suave en una dimensión.
float noise1(float x, float seed)
{
    float i = floor(x), f = fract(x);
    float u = f * f * (3.0 - 2.0 * f);
    return mix(hash(vec2(i, seed)), hash(vec2(i + 1.0, seed)), u) * 2.0 - 1.0;
}

vec4 splitAt(vec2 uv, vec2 offset)
{
    vec4 r = texture(tex, uv + offset), g = texture(tex, uv), b = texture(tex, uv - offset);
    return vec4(r.r, g.g, b.b, max(g.a, max(r.a, b.a)));
}

void main()
{
    vec2 uv = vTexcoord;
    int type = int(ubuf.info.x + 0.5);
    float time = ubuf.info.y;
    float aspect = ubuf.info.z;
    vec2 toSquare = vec2(aspect, 1.0);
    vec4 result;

    if (type == 36) { // ondas
        float amplitude = 0.05 * ubuf.p.x / 100.0;
        float frequency = 6.2831853 * (1.0 + 11.0 * ubuf.p.y / 100.0);
        float phase = time * 8.0 * ubuf.p.z / 100.0;
        vec2 q = uv + vec2(amplitude / aspect * sin(uv.y * frequency + phase), amplitude * 0.5 * sin(uv.x * frequency * aspect + phase));
        result = texture(tex, q);
    } else if (type == 37) { // onda en el agua
        vec2 d = (uv - 0.5) * toSquare;
        float r = length(d);
        float wave = sin(r * (15.0 + 75.0 * ubuf.p.y / 100.0) - time * 14.0 * ubuf.p.z / 100.0);
        float amplitude = 0.025 * ubuf.p.x / 100.0 * smoothstep(0.0, 0.1, r);
        result = texture(tex, uv + (d / max(r, 1e-4)) * wave * amplitude / toSquare);
    } else if (type == 38) { // remolino
        vec2 d = (uv - 0.5) * toSquare;
        float radius = 0.05 + 0.85 * ubuf.p.y / 100.0;
        float t = clamp(1.0 - length(d) / radius, 0.0, 1.0);
        float a = radians(ubuf.p.x) * t * t;
        vec2 q = vec2(cos(a) * d.x - sin(a) * d.y, sin(a) * d.x + cos(a) * d.y);
        result = texture(tex, 0.5 + q / toSquare);
    } else if (type == 39) { // abombar o hundir
        vec2 center = ubuf.p.zw / 100.0;
        vec2 d = (uv - center) * toSquare;
        float radius = 0.05 + 0.85 * ubuf.p.y / 100.0;
        float r = length(d) / radius;
        float scale = r < 1.0 ? pow(max(r, 1e-4), 0.8 * ubuf.p.x / 100.0) : 1.0;
        result = texture(tex, center + d * scale / toSquare);
    } else if (type == 40) { // cámara en mano
        float amount = ubuf.p.x / 100.0;
        float t = time * (0.5 + 7.0 * ubuf.p.y / 100.0);
        vec2 shift = vec2(noise1(t, 1.0) + 0.5 * noise1(t * 2.3, 2.0), noise1(t, 3.0) + 0.5 * noise1(t * 2.3, 4.0)) * 0.018 * amount;
        float a = noise1(t * 0.8, 5.0) * 0.025 * amount;
        vec2 d = (uv - 0.5) * toSquare / (1.0 + 0.1 * amount); // el acercamiento tapa los bordes
        d = vec2(cos(a) * d.x - sin(a) * d.y, sin(a) * d.x + cos(a) * d.y);
        result = texture(tex, 0.5 + d / toSquare + shift / toSquare);
    } else if (type == 41) { // pulso de zoom
        float beat = fract(time * ubuf.p.y / 60.0);
        float zoom = 1.0 + 0.18 * ubuf.p.x / 100.0 * exp(-5.0 * beat);
        result = texture(tex, 0.5 + (uv - 0.5) / zoom);
    } else if (type == 42) { // grano de película
        result = texture(tex, uv);
        float h = 0.0012 + 0.005 * ubuf.p.y / 100.0;
        vec2 cell = floor(uv * toSquare / h);
        float frame = mod(floor(time * 24.0), 512.0);
        float n = hash(cell + vec2(frame * 17.0, frame * 31.0)) - 0.5;
        float light = dot(result.rgb, kLuma);
        result.rgb = clamp(result.rgb + n * 0.45 * ubuf.p.x / 100.0 * (1.0 - 0.5 * light) * result.a, vec3(0.0), vec3(result.a));
    } else if (type == 43) { // interferencia digital
        float amount = ubuf.p.x / 100.0;
        float slot = mod(floor(time * (2.0 + 20.0 * ubuf.p.y / 100.0)), 1024.0);
        float band = floor(uv.y * (6.0 + floor(hash(vec2(slot, 1.0)) * 18.0)));
        float hit = step(1.0 - 0.45 * amount, hash(vec2(band, slot)));
        float shift = (hash(vec2(band, slot + 7.0)) - 0.5) * 0.18 * amount * hit;
        float split = 0.012 * amount * (0.3 + hit);
        result = splitAt(uv + vec2(shift, 0.0), vec2(split / aspect, 0.0));
        vec2 block = floor(uv * vec2(16.0 * aspect, 16.0));
        if (hash(block + vec2(slot, slot * 3.0)) > 1.0 - 0.025 * amount)
            result.rgb = clamp(result.gbr * 1.4, vec3(0.0), vec3(result.a));
    } else if (type == 44) { // separación de color
        float a = radians(ubuf.p.y);
        vec2 offset = vec2(cos(a), -sin(a)) * 0.025 * ubuf.p.x / 100.0 / toSquare;
        result = splitAt(uv, offset);
    } else if (type == 45) { // cinta VHS
        float amount = ubuf.p.x / 100.0;
        float frame = mod(floor(time * 30.0), 512.0);
        float line = floor(uv.y * 240.0);
        float jitter = (hash(vec2(line, frame)) - 0.5) * 0.004 * amount + 0.003 * amount * sin(uv.y * 30.0 + time * 6.0);
        float tracking = smoothstep(0.93, 1.0, uv.y); // banda inestable al pie
        jitter += tracking * (hash(vec2(line * 3.0, frame)) - 0.5) * 0.09 * amount;
        vec2 q = uv + vec2(jitter, 0.0);
        vec4 c = texture(tex, q);
        // El color se corre y se emborrona en horizontal; el brillo, no.
        vec3 bleed = vec3(0.0);
        for (int i = 0; i < 5; ++i)
            bleed += texture(tex, q + vec2((float(i) * 0.004 - 0.004) * amount, 0.0)).rgb;
        bleed /= 5.0;
        float light = dot(c.rgb, kLuma);
        vec3 rgb = mix(c.rgb, vec3(light) + (bleed - vec3(dot(bleed, kLuma))) * 0.85, amount);
        float speck = hash(floor(uv * vec2(320.0, 240.0)) + vec2(frame * 13.0, frame));
        rgb += (speck - 0.5) * 0.16 * amount * c.a + tracking * step(0.9, speck) * amount * c.a;
        rgb *= 1.0 - 0.12 * amount * step(0.5, fract(uv.y * 240.0));
        result = vec4(clamp(rgb, vec3(0.0), vec3(c.a)), c.a);
    } else if (type == 46) { // líneas de pantalla
        result = texture(tex, uv);
        float lines = 60.0 + 480.0 * ubuf.p.y / 100.0;
        float shade = 0.5 + 0.5 * cos(6.2831853 * uv.y * lines);
        result.rgb *= 1.0 - 0.65 * ubuf.p.x / 100.0 * shade;
    } else { // película antigua: sepia, parpadeo, rayas, motas y viñeta
        float amount = ubuf.p.x / 100.0;
        float frame = mod(floor(time * 18.0), 512.0);
        vec2 shake = vec2(hash(vec2(frame, 2.0)) - 0.5, hash(vec2(frame, 3.0)) - 0.5) * 0.006 * amount;
        vec4 c = texture(tex, uv + shake);
        float light = dot(c.rgb, kLuma);
        vec3 rgb = mix(c.rgb, light * vec3(1.12, 0.96, 0.72), amount);
        rgb *= 1.0 - 0.18 * amount * hash(vec2(frame, 9.0));
        for (int i = 0; i < 3; ++i) {
            float seed = frame + float(i) * 101.0;
            if (hash(vec2(seed, 5.0)) < 0.5)
                continue;
            float x = hash(vec2(seed, 6.0));
            float scratch = 1.0 - smoothstep(0.0, 0.0016, abs(uv.x - x));
            rgb = mix(rgb, vec3(0.9) * c.a, scratch * 0.7 * amount);
        }
        vec2 cell = floor(uv * vec2(24.0 * aspect, 24.0));
        if (hash(cell + vec2(frame * 7.0, frame * 11.0)) > 0.994) {
            vec2 inside = fract(uv * vec2(24.0 * aspect, 24.0)) - 0.5;
            rgb *= 1.0 - amount * (1.0 - smoothstep(0.08, 0.3, length(inside)));
        }
        vec2 d = uv - 0.5;
        rgb *= 1.0 - 0.9 * amount * dot(d, d);
        result = vec4(clamp(rgb, vec3(0.0), vec3(c.a)), c.a);
    }

    fragColor = result;
}
