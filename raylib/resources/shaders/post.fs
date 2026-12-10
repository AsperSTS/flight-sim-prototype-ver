#version 330

in vec2 fragTexCoord;
in vec4 fragColor;

uniform sampler2D texture0;
uniform sampler2D bloomTex; // bloom precalculado a media resolucion
uniform vec4 colDiffuse;

uniform vec2  uTexel;       // 1.0 / resolution
uniform float uSpeed;       // 0..1 high-speed radial blur
uniform float uGBlur;       // 0..1 G-LOC retinal blur & greyout
uniform float uHitFlash;    // 0..1 damage chromatic aberration + red edge
uniform float uFlash;       // 0..1 nearby explosion light flash
uniform float uBloom;       // 0..1 bloom intensity
uniform float uDaylight;    // 0..1 day/night factor for exposure
uniform float uAA;          // 1 = FXAA activo (el MSAA no aplica al FBO)

out vec4 finalColor;

// FXAA de calidad (basado en FXAA 3.11): busca el borde en ambos sentidos
// y reparte el pixel segun su posicion sobre el escalon, ademas de suavizar el
// subpixel (cables, alas finas). Es mucho mas limpio que el filtro de 5 puntos
// anterior, que dejaba escalones en bordes casi horizontales. Se usa
// textureLod para que el control de flujo no dependa de derivadas (algunos
// drivers de Windows lo exigen).
float lumaOf(vec3 c) { return dot(c, vec3(0.299, 0.587, 0.114)); }
vec3 fetch(vec2 uv) { return textureLod(texture0, uv, 0.0).rgb; }

vec3 fxaa(vec2 uv)
{
    vec3 cM = fetch(uv);
    float lM = lumaOf(cM);
    float lN = lumaOf(fetch(uv + vec2( 0.0, -1.0) * uTexel));
    float lS = lumaOf(fetch(uv + vec2( 0.0,  1.0) * uTexel));
    float lW = lumaOf(fetch(uv + vec2(-1.0,  0.0) * uTexel));
    float lE = lumaOf(fetch(uv + vec2( 1.0,  0.0) * uTexel));
    float lmin = min(lM, min(min(lN, lS), min(lW, lE)));
    float lmax = max(lM, max(max(lN, lS), max(lW, lE)));
    float range = lmax - lmin;
    if (range < max(0.0312, lmax * 0.125)) return cM;

    float lNW = lumaOf(fetch(uv + vec2(-1.0, -1.0) * uTexel));
    float lNE = lumaOf(fetch(uv + vec2( 1.0, -1.0) * uTexel));
    float lSW = lumaOf(fetch(uv + vec2(-1.0,  1.0) * uTexel));
    float lSE = lumaOf(fetch(uv + vec2( 1.0,  1.0) * uTexel));

    // Suavizado subpixel
    float lAvg = (lN + lS + lW + lE) * 0.25;
    float sub = clamp(abs(lAvg - lM) / range, 0.0, 1.0);
    sub = smoothstep(0.0, 1.0, sub);
    sub = sub * sub * 0.75;

    // Orientacion del borde
    float edgeH = abs(-2.0 * lW + lNW + lSW) + abs(-2.0 * lM + lN + lS) * 2.0
                + abs(-2.0 * lE + lNE + lSE);
    float edgeV = abs(-2.0 * lN + lNW + lNE) + abs(-2.0 * lM + lW + lE) * 2.0
                + abs(-2.0 * lS + lSW + lSE);
    bool horiz = edgeH >= edgeV;

    float stepLen = horiz ? uTexel.y : uTexel.x;
    float l1 = horiz ? lN : lW;
    float l2 = horiz ? lS : lE;
    float g1 = l1 - lM, g2 = l2 - lM;
    bool steep1 = abs(g1) >= abs(g2);
    float gradScaled = 0.25 * max(abs(g1), abs(g2));
    if (steep1) stepLen = -stepLen;
    float lAvgEdge = steep1 ? 0.5 * (l1 + lM) : 0.5 * (l2 + lM);

    vec2 pos = uv;
    if (horiz) pos.y += stepLen * 0.5; else pos.x += stepLen * 0.5;
    vec2 off = horiz ? vec2(uTexel.x, 0.0) : vec2(0.0, uTexel.y);
    vec2 uv1 = pos - off;
    vec2 uv2 = pos + off;
    float e1 = lumaOf(fetch(uv1)) - lAvgEdge;
    float e2 = lumaOf(fetch(uv2)) - lAvgEdge;
    bool r1 = abs(e1) >= gradScaled;
    bool r2 = abs(e2) >= gradScaled;
    if (!r1) uv1 -= off;
    if (!r2) uv2 += off;
    for (int i = 2; i < 12 && !(r1 && r2); ++i) {
        float q = (i < 6) ? 1.0 : ((i < 10) ? 2.0 : 4.0);
        if (!r1) { e1 = lumaOf(fetch(uv1)) - lAvgEdge; r1 = abs(e1) >= gradScaled; if (!r1) uv1 -= off * q; }
        if (!r2) { e2 = lumaOf(fetch(uv2)) - lAvgEdge; r2 = abs(e2) >= gradScaled; if (!r2) uv2 += off * q; }
    }
    float d1 = horiz ? (uv.x - uv1.x) : (uv.y - uv1.y);
    float d2 = horiz ? (uv2.x - uv.x) : (uv2.y - uv.y);
    bool dir1 = d1 < d2;
    float dFinal = min(d1, d2);
    float thick = max(d1 + d2, 1e-6);
    float pixOff = -dFinal / thick + 0.5;
    bool centerSmaller = lM < lAvgEdge;
    bool correct = ((dir1 ? e1 : e2) < 0.0) != centerSmaller;
    float finalOff = max(correct ? pixOff : 0.0, sub);
    vec2 fuv = uv;
    if (horiz) fuv.y += finalOff * stepLen; else fuv.x += finalOff * stepLen;
    return fetch(fuv);
}

vec3 aces(vec3 x)
{
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

void main()
{
    vec2 uv = fragTexCoord;
    vec2 fromCenter = uv - vec2(0.5);
    float dist2 = dot(fromCenter, fromCenter);
    float dist = sqrt(dist2);

    // 1. Base sample with optional hit chromatic aberration
    vec3 col;
    if (uHitFlash > 0.01) {
        vec2 ca = fromCenter * (uHitFlash * 0.016);
        col.r = texture(texture0, clamp(uv + ca, 0.001, 0.999)).r;
        col.g = texture(texture0, uv).g;
        col.b = texture(texture0, clamp(uv - ca, 0.001, 0.999)).b;
    } else {
        col = (uAA > 0.5) ? fxaa(uv) : texture(texture0, uv).rgb;
    }

    // 1b. Nitidez adaptativa tras el AA: la escena se escala (bilineal) y
    // pierde filo. Un unsharp muy leve lo devuelve sin reintroducir escalones.
    if (uAA > 0.5) {
        vec3 nb = texture(texture0, uv + vec2( uTexel.x, 0.0)).rgb
                + texture(texture0, uv + vec2(-uTexel.x, 0.0)).rgb
                + texture(texture0, uv + vec2(0.0,  uTexel.y)).rgb
                + texture(texture0, uv + vec2(0.0, -uTexel.y)).rgb;
        vec3 detail = col - nb * 0.25;
        col = clamp(col + detail * 0.28, 0.0, 1.0);
    }

    // 2. Speed radial motion blur (periphery only, keeps center/reticle sharp)
    if (uSpeed > 0.02 && dist > 0.14) {
        float radialK = uSpeed * smoothstep(0.14, 0.62, dist);
        vec2 stepUV = -fromCenter * (radialK * 0.014);
        vec3 acc = col;
        acc += texture(texture0, clamp(uv + stepUV * 1.0, 0.001, 0.999)).rgb;
        acc += texture(texture0, clamp(uv + stepUV * 2.0, 0.001, 0.999)).rgb;
        acc += texture(texture0, clamp(uv + stepUV * 3.0, 0.001, 0.999)).rgb;
        col = mix(col, acc * 0.25, radialK * 0.65);
    }

    // 3. G-LOC retinal blur + peripheral desaturation
    if (uGBlur > 0.01) {
        float r = uGBlur * 7.5;
        vec3 b = col;
        b += texture(texture0, clamp(uv + uTexel * vec2( r,  0.0), 0.001, 0.999)).rgb;
        b += texture(texture0, clamp(uv + uTexel * vec2(-r,  0.0), 0.001, 0.999)).rgb;
        b += texture(texture0, clamp(uv + uTexel * vec2( 0.0,  r), 0.001, 0.999)).rgb;
        b += texture(texture0, clamp(uv + uTexel * vec2( 0.0, -r), 0.001, 0.999)).rgb;
        b += texture(texture0, clamp(uv + uTexel * vec2( r * 0.7,  r * 0.7), 0.001, 0.999)).rgb;
        b += texture(texture0, clamp(uv + uTexel * vec2(-r * 0.7, -r * 0.7), 0.001, 0.999)).rgb;
        b += texture(texture0, clamp(uv + uTexel * vec2( r * 0.7, -r * 0.7), 0.001, 0.999)).rgb;
        b += texture(texture0, clamp(uv + uTexel * vec2(-r * 0.7,  r * 0.7), 0.001, 0.999)).rgb;
        col = mix(col, b / 9.0, clamp(uGBlur * 0.85, 0.0, 0.85));
        float grey = dot(col, vec3(0.299, 0.587, 0.114));
        col = mix(col, vec3(grey), uGBlur * 0.70);
    }

    // 4. Multi-scale bloom for flares, tracers, afterburners, explosions & sun
    if (uBloom > 0.01) {
        // El bloom ya viene desenfocado a media resolucion. Una sola muestra
        // sustituye a los 8 taps a pantalla completa.
        col += texture(bloomTex, uv).rgb * (0.48 * uBloom);
    }

    // 5. Dynamic explosion flash
    if (uFlash > 0.005) {
        col += vec3(1.0, 0.74, 0.42) * (uFlash * 0.28);
    }

    // 6. Subtle filmic tone-mapping (blended so HUD/sky colors stay faithful)
    float expScale = mix(1.06, 1.02, uDaylight);
    vec3 mapped = aces(col * expScale);
    col = mix(col, mapped, 0.38);

    // 7. Damage red vignette + subtle optical vignette
    float vig = smoothstep(0.45, 0.92, dist);
    col *= (1.0 - vig * 0.14);
    if (uHitFlash > 0.01) {
        float redEdge = smoothstep(0.22, 0.78, dist) * uHitFlash;
        col = mix(col, vec3(0.85, 0.08, 0.06), clamp(redEdge * 0.65, 0.0, 0.65));
    }

    finalColor = vec4(clamp(col, 0.0, 1.0), 1.0) * colDiffuse * fragColor;
}
