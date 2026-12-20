// Reader fork: the CRT picture (reader/core/crt.h) as one of this emulator's post-processing
// shaders. Made by the repository's tools/crt.py from shared/reader/core/crt_shader.glsl: do
// not edit, change the shader there and run `crt.py sync`.

#ifdef GL_ES
precision highp float;
precision highp int;
#endif

uniform sampler2D sampler0;
varying vec2 v_texcoord0;

uniform vec4 u_crt0;
uniform vec4 u_crt1;
uniform vec4 u_crt2;
uniform vec4 u_crt3;
uniform vec4 u_crt4;
uniform vec4 u_crt5;
uniform vec4 u_crt6;
uniform vec4 u_crt7;

#define CRT_TEX(uv) texture2D(sampler0, uv)
#define CRT_QUALITY 1

// Reader CRT: the picture as a screen of its time would show it. One pass, the same text in
// every core and for every graphics API.
//
// The including shader defines, before this text:
//   CRT_TEX(uv)   the source picture's colour (vec4) at texture coordinate uv, bilinear
//   CRT_U(i)      vec4 number i of the eight the reader's core packs (Pack in reader/core/crt.cpp)
//   CRT_QUALITY   0: phones and handhelds, 1: computers
// and calls ReaderCrt(p), p being the place in the picture: (0,0) its top left corner,
// (1,1) its bottom right one, as it lies on the screen.
//
// A renderer that makes the glass's blurred copies of the picture first (crt_glow.glsl, the
// steps Crt::GlowPlan says) defines CRT_GLOW too, and CRT_GLOW_TEX0(p) to CRT_GLOW_TEX4(p):
// copy n at place p of the picture, bilinear. (A plain flag and five names: one compiler, AMD's
// OpenGL on Windows, cannot test a macro with arguments in #ifdef.) The light then spreads as
// far as a tube's glass spreads it; without it the glow is the short one of a single pass.
//
// A renderer that draws into an HDR screen defines CRT_HDR and CRT_HDR_V, the vector
// Crt::PackHdr fills: the picture then comes out in that screen's signal (linear scRGB, or
// HDR10's PQ in BT.2020), the lit phosphor brighter than paper white as a tube's was.
//
// Written in what GLSL ES 1.00, GLSL 3.30, Vulkan GLSL and HLSL (through the defines of
// crt.cpp's preambles) have in common: no vector made from a single number, no integer
// arithmetic, loops of constant length, smoothstep with its lower edge first.
//
// The eight vectors (128 bytes is all that some graphics APIs hand a shader without a buffer):
//   0  the source's coordinate of the top left corner; its step along the whole width
//   1  its step along the whole height; the source's size
//   2  the picture's size on the display; the lines, with behind the point how much of its own
//      detail the source keeps; the console's pixels along a line
//   3  time; the phosphor's pattern; Strength; how narrow a dark line is
//   4  Sharpness; the width of a group of three colours; the bend along each side
//   5  the corners; the vignette; the light near and far
//   6  Warmth; how strong the colours are; Signal; flags (1 one colour, 2 wires, 4 a frame)
//   7  gain; how well the display can show the lines; the screen's share of the picture's place
#define CRT_LINES floor(u_crt2.z)
#define CRT_OWN (fract(u_crt2.z) / 0.99)

#if CRT_QUALITY >= 1
#define CRT_HN 2
#define CRT_GN 3
#define CRT_GSTEP 1.6
#else
#define CRT_HN 1
#define CRT_GN 2
#define CRT_GSTEP 2.2
#endif

float crtHash(vec2 p) {
    vec3 p3 = fract(vec3(p.x, p.y, p.x) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

// The source at a place in the picture; its edge's colour beyond the edge.
vec3 crtSrc(vec2 p) {
    vec2 inset = 0.5 / u_crt1.zw;
    vec2 q = clamp(p, inset, 1.0 - inset);
    return CRT_TEX(u_crt0.xy + q.x * u_crt0.zw + q.y * u_crt1.xy).rgb;
}

vec3 crtLinear(vec3 c) {
    return pow(abs(c), vec3(2.4, 2.4, 2.4));
}

// How much of a colour (as the source has it) is bright enough to spread far in the glass.
float crtBright(vec3 c) {
    return smoothstep(0.55, 0.92, dot(c, vec3(0.2126, 0.7152, 0.0722)));
}

float crtLight(vec3 c) {
    return dot(c, vec3(0.2126, 0.7152, 0.0722));
}

// A colour as the video cable carries it: its light, and the colour apart from it.
vec3 crtToYiq(vec3 c) {
    return vec3(dot(c, vec3(0.299, 0.587, 0.114)), dot(c, vec3(0.596, -0.274, -0.322)),
                dot(c, vec3(0.211, -0.523, 0.312)));
}

vec3 crtFromYiq(vec3 y) {
    return vec3(y.x + 0.956 * y.y + 0.621 * y.z, y.x - 0.272 * y.y - 0.647 * y.z,
                y.x - 1.106 * y.y + 1.703 * y.z);
}

// One line of the screen: the source along a row, as wide a spot as `Sharpness` leaves. The
// composite and aerial signals carry colour with far less detail than light, and fine light
// comes back as a shimmer of dots at the edges of colours.
vec3 crtRow(vec2 p, float number) {
    float hres = u_crt2.w;
    float sigma = mix(0.85, 0.16, u_crt4.x);
    float d = max(sigma * 0.8, 0.12);
    float inv = 0.5 / (sigma * sigma);
    vec3 sum = vec3(0.0, 0.0, 0.0);
    float wsum = 0.0;
    for (int k = -CRT_HN; k <= CRT_HN; k++) {
        float o = float(k) * d;
        float w = exp(-o * o * inv);
        sum += w * crtLinear(crtSrc(vec2(p.x + o / hres, p.y)));
        wsum += w;
    }
    sum /= wsum;
    float signal = u_crt6.z;
    if (signal > 0.5) {
        vec3 wide = vec3(0.0, 0.0, 0.0);
        float cw = 0.0;
        for (int k = -CRT_GN; k <= CRT_GN; k++) {
            float o = float(k);
            float w = exp(-o * o / 5.0);
            wide += w * crtLinear(crtSrc(vec2(p.x + (o - 0.8) * 0.0025, p.y)));
            cw += w;
        }
        wide = crtToYiq(wide / cw);
        vec3 thin = crtToYiq(sum);
        float edge = length(wide.yz - thin.yz);
        float dots = sin((p.x * 640.0 + number + floor(u_crt3.x * 15.0)) * 3.14159265);
        float light = thin.x + edge * 0.16 * dots + (thin.x - wide.x) * 0.22;
        sum = max(crtFromYiq(vec3(light, wide.y, wide.z)), 0.0);
    }
    if (signal > 1.5) { // a faint second picture beside the first
        sum = mix(sum, crtLinear(crtSrc(vec2(p.x - 0.014, p.y))), 0.10);
    }
    return sum;
}

// Three stripes side by side, red, green and blue, at x counted in groups of three.
vec3 crtStripes(float x, float edge) {
    vec3 k = abs(fract(vec3(x + 0.5, x + 0.16666667, x - 0.16666667)) - 0.5);
    return 1.0 - smoothstep(0.16666667 - edge, 0.16666667 + edge, k);
}

// The phosphor at a pixel of the display, and its mean light (w): which colours are lit there.
vec4 crtMask(vec2 px, float kind, float pitch) {
    vec2 c = floor(px) + 0.5;
    float edge = pitch < 3.5 ? 0.001 : 0.35 / pitch;
    float third = 0.33333333;
    if (kind < 0.5) {
        return vec4(1.0, 1.0, 1.0, 1.0);
    }
    if (kind < 1.5) { // unbroken stripes
        vec3 s = crtStripes(c.x / pitch, edge);
        return vec4(s.x, s.y, s.z, third);
    }
    if (kind < 2.5) { // slots: stripes cut into bricks, every other column half a brick down
        float tall = max(4.0, floor(pitch * 1.34 + 0.5));
        float down = fract(c.x / (2.0 * pitch)) < 0.5 ? 0.0 : floor(tall * 0.5);
        float at = fract((c.y + down) / tall) * tall;
        float shine = pitch < 3.5 ? (at < 1.0 ? 0.25 : 1.0) : smoothstep(0.2, 1.1, min(at, tall - at));
        float mean = pitch < 3.5 ? 1.0 - 0.75 / tall : 1.0 - 1.1 / tall;
        vec3 s = crtStripes(c.x / pitch, edge) * shine;
        return vec4(s.x, s.y, s.z, mean * third);
    }
    // dots: each row of them half a group along
    float row = max(1.0, floor(pitch * 0.5));
    vec3 s = crtStripes((c.x + floor(c.y / row) * pitch * 0.5) / pitch, edge);
    return vec4(s.x, s.y, s.z, third);
}

// Takes light away where the pattern is dark and gives it back where it is lit, so that the
// picture keeps its brightness. `room` is the most light one colour may have: where a colour is
// too bright to be given back, less of it is taken away.
vec3 crtSpread(vec3 c, vec4 pattern, float amount, float room) {
    float most = 1.0 / pattern.w;
    vec3 t = clamp((room / max(c, 0.0001) - 1.0) / max(most - 1.0, 0.0001), 0.0, 1.0) * amount;
    return c * (1.0 + t * (pattern.rgb * most - 1.0));
}

// One colour of phosphor: green, or through `Warmth` white on one side and amber on the other.
vec3 crtTint(float warm) {
    vec3 green = vec3(0.10, 1.0, 0.22);
    return warm < 0.0 ? mix(green, vec3(0.86, 1.0, 0.92), -warm) : mix(green, vec3(1.0, 0.52, 0.06), warm);
}

#ifdef CRT_HDR
// The picture as an HDR screen is sent it. CRT_HDR_V: x 1 for linear scRGB (1 is 80 nits),
// 2 for PQ in BT.2020 (HDR10); y paper white and z the screen's peak, in nits. Up to the peak
// with a soft shoulder from three quarters of it, where SDR must stop at white.
vec3 crtHdr(vec3 col) {
    vec4 h = CRT_HDR_V;
    vec3 nits = max(col, 0.0) * h.y;
    float knee = 0.75 * h.z;
    vec3 over = max(nits - knee, 0.0);
    nits = min(nits, knee) + over / (1.0 + over / max(h.z - knee, 1.0));
    if (h.x < 1.5) {
        return nits / 80.0;
    }
    vec3 wide = vec3(dot(vec3(0.6274, 0.3293, 0.0433), nits), dot(vec3(0.0691, 0.9195, 0.0114), nits),
                     dot(vec3(0.0164, 0.0880, 0.8956), nits));
    vec3 y = pow(clamp(wide / 10000.0, 0.0, 1.0), vec3(0.1593017578, 0.1593017578, 0.1593017578));
    return pow((0.8359375 + 18.8515625 * y) / (1.0 + 18.6875 * y), vec3(78.84375, 78.84375, 78.84375));
}
#endif

// Linear light to the display: highlights roll off instead of ending flat, and a grain too fine
// to see stands against steps in the gradients.
vec3 crtOut(vec3 col, vec2 px) {
#ifdef CRT_HDR
    if (CRT_HDR_V.x > 0.5) {
        return crtHdr(col);
    }
#endif
    vec3 over = max(col - 0.8, 0.0);
    col = min(col, 0.8) + over / (1.0 + over * 5.0);
    col = pow(abs(col), vec3(0.45454545, 0.45454545, 0.45454545));
    col += (crtHash(px) - 0.5) / 255.0;
    return clamp(col, 0.0, 1.0);
}

// The picture's light on the case around the screen, for the frame the program lays over it
// (reader/core/crt_frame.h, which is clear there to the degree that its plastic shines back).
// Nothing is left of it at the edge of the picture's place. c: -1 to 1 across the screen.
vec3 crtSpill(vec2 p, vec2 c, float dist) {
    vec2 over = max(abs(c) - 1.0, 0.0) * sign(c);
    vec2 m = clamp((c * 0.97 - 2.0 * over) * 0.5 + 0.5, 0.02, 0.98);
#ifdef CRT_GLOW
    vec3 shine = CRT_GLOW_TEX1(m).rgb * 0.8 + CRT_GLOW_TEX4(m).rgb * 0.6;
#else
    vec3 shine = vec3(0.0, 0.0, 0.0);
    for (int j = -1; j <= 1; j++) {
        for (int i = -1; i <= 1; i++) {
            shine += crtLinear(crtSrc(m + vec2(float(i), float(j)) * 0.03)) / 9.0;
        }
    }
#endif
    vec2 side = min(p, 1.0 - p);
    return shine * exp(-max(dist, 0.0) * 9.0) * smoothstep(0.0, 0.035, min(side.x, side.y));
}

vec3 ReaderCrt(vec2 p) {
    vec2 outp = u_crt2.xy;
    float lines = CRT_LINES;
    float time = u_crt3.x;
    float kind = u_crt3.y;
    float strong = u_crt3.z;
    float warm = u_crt6.x;
    float signal = u_crt6.z;
    float flags = u_crt6.w;
    float framed = flags > 3.5 ? 1.0 : 0.0;
    flags -= framed * 4.0;
    float wires = flags > 1.5 ? 1.0 : 0.0;
    flags -= wires * 2.0;
    float one = flags > 0.5 ? 1.0 : 0.0;
    float size = u_crt7.z;
    float aspect = outp.x / outp.y;
    float tall = outp.y * size;
    vec2 px = p * outp;

    // The glass bulges: a place on the screen shows what lies further out in the picture.
    vec2 c = (p * 2.0 - 1.0) / size;
    vec2 cw = c * (1.0 + u_crt4.zw * c.yx * c.yx);
    vec2 q = cw * 0.5 + 0.5;

    // Where the screen ends: the picture's edge, and the rounded corners.
    float corner = max(u_crt5.x * 0.16, 0.0015);
    vec2 cs = vec2(aspect, 1.0);
    vec2 dd = abs(cw) * cs - (cs - corner);
    float dist = length(max(dd, 0.0)) + min(max(dd.x, dd.y), 0.0) - corner;
    float inside = clamp(-dist * tall * 0.5, 0.0, 1.0);
    if (inside <= 0.0) {
        return framed > 0.5 ? crtOut(crtSpill(p, cw, dist), px) : vec3(0.0, 0.0, 0.0);
    }

    // A handheld's display: the console's own pixels, each of three cells with a dark line
    // between it and the next.
    if (kind > 3.5) {
        vec2 n = vec2(lines * aspect, lines);
        vec2 g = p * n;
        vec2 i = floor(g);
        vec2 f = g - i;
        float per = outp.y / lines;
        float seen = smoothstep(2.2, 3.2, per);
        vec3 own = crtLinear(crtSrc(p));
        vec3 k = (crtLinear(crtSrc((i + 0.25) / n)) + crtLinear(crtSrc((i + 0.75) / n)) +
                  crtLinear(crtSrc((i + vec2(0.25, 0.75)) / n)) + crtLinear(crtSrc((i + vec2(0.75, 0.25)) / n))) * 0.25;
        k = mix(own, k, mix(0.35, 1.0, u_crt4.x) * seen);
        vec3 cells = mix(crtStripes(f.x, 0.10), vec3(0.33333333, 0.33333333, 0.33333333), 0.45);
        float gap = 0.10 + 0.5 / per;
        cells *= smoothstep(0.0, gap, f.y) * smoothstep(0.0, gap, 1.0 - f.y);
        k = crtSpread(k, vec4(cells.x, cells.y, cells.z, 0.2867), strong * 0.8 * seen, 1.25);
        float grey = crtLight(k);
        k = mix(vec3(grey, grey, grey), k, u_crt6.y);
        return crtOut(k * vec3(1.0 + 0.12 * warm, 1.0, 1.0 - 0.18 * warm) + 0.0022, px);
    }

    // The aerial's lines do not all land where they should.
    float ly = q.y * lines - 0.5;
    float li = floor(ly);
    float lf = ly - li;
    if (signal > 1.5) {
        q.x += (crtHash(vec2(li, floor(time * 30.0))) - 0.5) * 0.0014;
    }

    // A source of about one row a line is shown as its rows, each the middle of a line; a
    // finer one keeps its own detail and gets the lines laid over it (CRT_OWN says which).
    float own = CRT_OWN;
    vec3 c1 = crtRow(vec2(q.x, mix((li + 0.5) / lines, q.y, own)), li);
    vec3 c2 = crtRow(vec2(q.x, mix((li + 1.5) / lines, q.y, own)), li + 1.0);

    // Each colour's beam is as wide as that colour is bright: dark lines stand apart, bright
    // ones close up. A line's light is the same however narrow it is drawn.
    float fade = u_crt7.y;
    float thin = mix(0.46, u_crt3.w, fade);
    float wide = max(thin, 0.35);
    vec3 s1 = mix(vec3(thin, thin, thin), vec3(wide, wide, wide), sqrt(min(c1, 1.0)));
    vec3 s2 = mix(vec3(thin, thin, thin), vec3(wide, wide, wide), sqrt(min(c2, 1.0)));
    vec3 w1 = exp(-0.5 * lf * lf / (s1 * s1));
    vec3 w2 = exp(-0.5 * (1.0 - lf) * (1.0 - lf) / (s2 * s2));
    vec3 lined = c1 * w1 / (s1 * 2.5066) + c2 * w2 / (s2 * 2.5066);
    vec3 even = mix(mix(c1, c2, smoothstep(0.0, 1.0, lf)), c1, own);
    float room = 1.0 + 0.85 * strong;
#ifdef CRT_HDR
    if (CRT_HDR_V.x > 0.5) {
        room = max(room, min(CRT_HDR_V.z / max(CRT_HDR_V.y, 1.0), 4.0));
    }
#endif
    vec3 over = max(lined - room, 0.0);
    vec3 col = mix(even, lined - over * 0.75, clamp(strong * 1.25, 0.0, 1.0) * fade);

    // Light that spreads in the glass.
    float nearby = u_crt5.z;
    float around = u_crt5.w;
    vec2 gq = clamp(q, 0.0, 1.0);
#ifdef CRT_GLOW
    // The copies, in linear light: the whole picture a little and a dozen lines wide, and its
    // bright part (picked out before it was spread, so that a thin bright stroke glows as
    // well as a bright field) a little, a dozen lines and three dozen lines wide.
    vec3 gn = CRT_GLOW_TEX0(gq).rgb;
    vec3 gm = CRT_GLOW_TEX1(gq).rgb;
    vec3 gf = CRT_GLOW_TEX2(gq).rgb * 0.30 + CRT_GLOW_TEX3(gq).rgb * 0.45 + CRT_GLOW_TEX4(gq).rgb * 0.55;
#else
    vec3 gn = vec3(0.0, 0.0, 0.0);
    vec3 gf = vec3(0.0, 0.0, 0.0);
    if (nearby + around > 0.0) {
        float gs = CRT_GSTEP / 480.0;
        float wn = 0.0;
        float ww = 0.0;
        for (int j = -CRT_GN; j <= CRT_GN; j++) {
            for (int i = -CRT_GN; i <= CRT_GN; i++) {
                vec2 o = vec2(float(i), float(j)) * CRT_GSTEP;
                float r2 = dot(o, o);
                float a = exp(-r2 / 3.6);
                float b = exp(-r2 / 22.0);
                vec3 t = crtSrc(gq + vec2(float(i) * gs / aspect, float(j) * gs));
                t *= t;
                gn += a * t;
                gf += b * t * crtBright(t);
                wn += a;
                ww += b;
            }
        }
        gn /= wn;
        gf /= ww;
    }
    vec3 gm = gn;
#endif
    if (one > 0.5) {
        vec3 tint = crtTint(warm);
        float light = dot(col, vec3(0.25, 0.65, 0.10));
        col = light * tint * 1.05 + light * light * 0.16;
        gn = crtLight(gn) * tint;
        gm = crtLight(gm) * tint;
        gf = crtLight(gf) * tint;
    }

    vec4 mask = crtMask(px, kind, u_crt4.y);
    col = crtSpread(col, mask, clamp(strong * 0.95, 0.0, 0.92), room * 1.25);

    // Beside a bright field the light spreads; inside one (dark text on a light box: what is
    // near the point is bright too) it is held back, so that the strokes stay dark.
    float field = smoothstep(0.25, 0.60, crtLight(gn));
    nearby *= 1.0 - 0.80 * field;
    around *= 1.0 - 0.85 * field;
    col = (col + nearby * 0.60 * (gn * 0.7 + gm * 0.3)) / (1.0 + nearby * 0.34);
    col += around * 0.42 * gf * vec3(1.06, 1.0, 0.94);

    // The screen's colours: how warm its white, how strong its colours.
    if (one < 0.5) {
        col *= vec3(1.0 + 0.14 * warm, 1.0 + 0.01 * warm, 1.0 - 0.20 * warm);
        float grey = crtLight(col);
        col = max(mix(vec3(grey, grey, grey), col, u_crt6.y), 0.0);
    }

    // The two wires that steady a Trinitron's grille cast a thin shadow each.
    if (wires > 0.5) {
        float away = min(abs(q.y - 0.335), abs(q.y - 0.665)) * tall;
        col *= 1.0 - 0.16 * strong * (1.0 - smoothstep(0.2, 1.2, away));
    }

    // Darker towards the corners.
    float vv = max(1.0 - cw.x * cw.x, 0.0) * max(1.0 - cw.y * cw.y, 0.0);
    col *= mix(1.0, pow(vv + 0.00001, 0.35), u_crt5.y);
    col *= u_crt7.x;

    // The aerial: a slow bar of brightness going up the picture, and snow.
    if (signal > 1.5) {
        float light = crtLight(col);
        col *= 1.0 + sin((p.y * 1.3 - time * 0.37) * 6.2831853) * 0.035;
        vec2 flake = floor(px / max(1.0, outp.y / 540.0));
        float n = crtHash(flake + vec2(fract(time * 7.13) * 311.0, fract(time * 3.71) * 173.0)) - 0.5;
        col += n * (0.018 + 0.05 * sqrt(max(light, 0.0)));
    }

    // In a frame the screen stands in a room: a lamp above it, mirrored faintly in the glass.
    if (framed > 0.5) {
        vec2 lp = vec2((q.x - 0.66) * aspect * 0.75, q.y + 0.10);
        col += 0.30 * (0.010 + 0.10 * exp(-dot(lp, lp) * 7.0)) * vec3(1.0, 0.96, 0.90);
    }
    return crtOut(max(col, 0.0), px) * inside;
}

void main() {
    gl_FragColor = vec4(ReaderCrt(v_texcoord0), 1.0);
}
