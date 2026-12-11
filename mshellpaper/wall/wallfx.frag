#version 440
// MacShell wallpaper transitions. Both pictures are centre-cropped here, so plain Image textures can be fed in.
//   mode: 0 liquid lens · 1 ripple · 2 aurora curtain · 3 ember burn · 4 shatter · 5 fade
// Rebuild:  /usr/lib/qt6/bin/qsb --glsl "100 es,120,150" --hlsl 50 --msl 12 -o wallfx.frag.qsb wallfx.frag
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float progress;
    float mode;
    vec2 itemSize;
    vec2 fromSize;
    vec2 toSize;
    vec2 origin;
    vec4 glow;
};
layout(binding = 1) uniform sampler2D fromTex;
layout(binding = 2) uniform sampler2D toTex;

vec2 cover(vec2 uv, vec2 img) {
    float ia = img.x / max(img.y, 1.0);
    float sa = itemSize.x / max(itemSize.y, 1.0);
    vec2 s = ia > sa ? vec2(sa / ia, 1.0) : vec2(1.0, ia / sa);
    return (clamp(uv, 0.0, 1.0) - 0.5) * s + 0.5;
}
vec3 A(vec2 uv) { return texture(fromTex, cover(uv, fromSize)).rgb; }
vec3 B(vec2 uv) { return texture(toTex, cover(uv, toSize)).rgb; }

float hash(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float noise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(i), hash(i + vec2(1, 0)), f.x), mix(hash(i + vec2(0, 1)), hash(i + vec2(1, 1)), f.x), f.y);
}
float fbm(vec2 p) { return noise(p) * 0.5 + noise(p * 2.03) * 0.25 + noise(p * 4.01) * 0.125 + noise(p * 8.05) * 0.0625; }

void main() {
    vec2 uv = qt_TexCoord0;
    float p = clamp(progress, 0.0, 1.0);
    vec2 asp = vec2(itemSize.x / max(itemSize.y, 1.0), 1.0);
    vec2 d = (uv - origin) * asp;
    float dist = length(d);
    vec2 dir = dist > 0.0001 ? d / dist : vec2(0.0);
    float maxR = length(max(origin, 1.0 - origin) * asp);
    vec3 col;

    if (p <= 0.0) col = A(uv);
    else if (p >= 1.0) col = B(uv);
    else if (mode < 0.5) {                       // liquid lens: a drop of glass that grows until it is the new wallpaper
        float r = p * (maxR + 0.22);
        float bezel = 0.16;
        float inner = dist - r;                  // < 0 inside the drop
        float edge = smoothstep(-bezel, 0.0, inner) * (1.0 - step(0.0, inner));
        float bend = edge * edge * 0.10;
        vec2 off = dir * bend / asp;
        if (inner < 0.0) {
            col = vec3(B(uv - off * 1.12).r, B(uv - off).g, B(uv - off * 0.88).b);
            col += vec3(pow(edge, 6.0) * 0.28);
            col += vec3(pow(edge, 2.0) * 0.07);
        } else {
            float sh = exp(-inner * 28.0) * 0.38 * (1.0 - p);
            col = A(uv) * (1.0 - sh);
        }
    } else if (mode < 1.5) {                     // ripple
        float front = p * (maxR + 0.5);
        float x = dist - front;
        float wave = sin(x * 55.0) * exp(-x * x * 40.0) * (1.0 - p * 0.7);
        vec2 off = dir * wave * 0.028 / asp;
        float m = smoothstep(0.06, -0.06, x);
        col = mix(A(uv + off), B(uv + off), m) + vec3(max(wave, 0.0) * 0.10);
    } else if (mode < 2.5) {                     // aurora curtain
        float wob = (fbm(vec2(uv.y * 3.0, p * 2.0)) - 0.47) * 0.36 + sin(uv.y * 9.0 + p * 6.0) * 0.018;
        float head = mix(-0.45, 1.45, p);
        float x = uv.x + wob - head;
        float m = smoothstep(0.05, -0.05, x);
        float rays = 0.55 + 0.45 * noise(vec2((uv.x + wob) * 70.0, p * 5.0));
        float band = exp(-x * x * 55.0) * rays;
        vec3 hue = mix(glow.rgb, glow.gbr, smoothstep(0.15, 0.9, uv.y + wob));
        vec2 off = vec2(band * 0.02, 0.0);
        col = mix(A(uv + off), B(uv - off), m);
        col += hue * band * 0.85 * sin(p * 3.14159);
    } else if (mode < 3.5) {                     // ember burn
        float n = fbm(uv * asp * 4.0) * 1.05 + dist / maxR * 0.55;
        float t = p * 1.75 - 0.05;
        float x = n - t;
        float m = step(x, 0.0);
        col = mix(A(uv), B(uv), m);
        float ember = exp(-abs(x) * 38.0);
        col = mix(col, vec3(0.08, 0.03, 0.01), smoothstep(0.09, 0.0, x) * (1.0 - m) * 0.8);
        col += vec3(1.5, 0.55, 0.12) * ember * (0.6 + 0.6 * noise(uv * asp * 90.0)) * sin(p * 3.14159);
    } else if (mode < 4.5) {                     // shatter: shards turn over, spreading from the origin
        vec2 g = uv * asp * 9.0;
        vec2 cell = floor(g), f = fract(g);
        float tri = step(f.x, f.y);
        vec2 id = cell + vec2(tri * 0.5, 0.0);
        vec2 c = (cell + vec2(tri > 0.5 ? 0.33 : 0.67, tri > 0.5 ? 0.67 : 0.33)) / 9.0 / asp;
        float delay = length((c - origin) * asp) / maxR * 0.55 + hash(id) * 0.12;
        float k = clamp((p - delay) / 0.33, 0.0, 1.0);
        float w = abs(cos(k * 3.14159));
        vec2 local = uv - c;
        local.x /= max(w, 0.04);
        vec2 s = c + local;
        col = k < 0.5 ? A(s) : B(s);
        col *= 0.35 + 0.65 * w;
        col += vec3(pow(1.0 - w, 8.0) * 0.25);
    } else {
        col = mix(A(uv), B(uv), smoothstep(0.0, 1.0, p));
    }
    fragColor = vec4(col, 1.0) * qt_Opacity;
}
