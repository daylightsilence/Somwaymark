precision highp float;
varying vec2 uv;
uniform sampler2D tex;
uniform vec2 src;      // picture size in SNES pixels
uniform vec2 dst;      // size on screen in real pixels
uniform float crt;     // 0 sharp pixels, 1 soft CRT, 2 strong CRT

vec3 px(vec2 p) {
    vec3 c = texture2D(tex, (p + 0.5) / src).rgb;
    return c * c;                                   // to roughly linear light
}

// One scanline: sharp vertically, softened horizontally like a tube.
vec3 line(float x, float y) {
    float i = floor(x - 0.5), f = clamp((x - 0.5 - i - 0.5) * 2.4 + 0.5, 0.0, 1.0);   // steep edges keep it crisp
    float k = src.x / 256.0;
    vec4 d = vec4(1.0 + f, f, 1.0 - f, 2.0 - f) / k;
    vec4 w = exp(-4.0 * d * d);
    w /= dot(w, vec4(1.0));
    return px(vec2(i - 1.0, y)) * w.x + px(vec2(i, y)) * w.y + px(vec2(i + 1.0, y)) * w.z + px(vec2(i + 2.0, y)) * w.w;
}

void main() {
    if (crt < 0.5) {
        // Sharp pixels: sample the middle of each SNES pixel, and blend only within the one
        // real pixel that straddles two of them, so uneven scaling does not shimmer.
        vec2 p = uv * src, s = max(dst / src, 1.0);
        vec2 f = fract(p) - 0.5, hold = 0.5 - 0.5 / s;
        vec2 c = floor(p) + 0.5 + (f - clamp(f, -hold, hold)) * s;
        gl_FragColor = vec4(texture2D(tex, c / src).rgb, 1.0);
        return;
    }
    float strong = crt - 1.0;
    vec2 q = uv * 2.0 - 1.0;
    q *= 1.0 + vec2(q.y * q.y, q.x * q.x) * 0.035 * strong;
    vec2 edge = smoothstep(vec2(1.0), vec2(1.0) - 6.0 / dst, abs(q));
    vec2 p = (q * 0.5 + 0.5) * src;
    float lines = min(src.y, 240.0), ly = p.y / src.y * lines, row = floor(ly);
    float per = dst.y / lines;                      // real pixels for each scanline
    vec3 sum = vec3(0.0);
    for (int i = -1; i <= 1; i++) {
        float r = row + float(i);
        vec3 c = line(p.x, clamp((r + 0.5) * src.y / lines - 0.5, 0.0, src.y - 1.0));
        float d = ly - (r + 0.5);
        vec3 wide = mix(vec3(0.30), vec3(0.46), c);  // bright lines bloom wider
        sum += c * exp(-d * d / (2.0 * wide * wide)) * 0.80 / wide * 0.5;
    }
    float show = clamp((per - 1.6) / 1.4, 0.0, 1.0) * mix(0.55, 0.95, strong);
    vec3 flat_ = line(p.x, floor(p.y));
    vec3 c = mix(flat_, sum, show);
    // Shadow mask in triads, following real screen pixels.
    float m = mod(gl_FragCoord.x, 3.0);
    vec3 mask = vec3(m < 1.0 ? 1.0 : 0.0, m >= 1.0 && m < 2.0 ? 1.0 : 0.0, m >= 2.0 ? 1.0 : 0.0);
    float amt = mix(0.08, 0.30, strong);
    c *= mix(vec3(1.0), mask * 3.0, amt * 0.6);
    c *= 1.0 + 0.18 * strong;
    vec2 v = q * q;
    c *= 1.0 - mix(0.08, 0.22, strong) * v.x * v.y;
    gl_FragColor = vec4(sqrt(clamp(c, 0.0, 1.0)) * edge.x * edge.y, 1.0);
}
