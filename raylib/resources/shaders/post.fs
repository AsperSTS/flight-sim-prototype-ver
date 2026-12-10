#version 330

in vec2 fragTexCoord;
in vec4 fragColor;

uniform sampler2D texture0;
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

// FXAA compacto. Se aplica al color base antes del bloom y del tone mapping:
// suaviza los bordes geometricos sin tocar el HUD, que se dibuja despues.
vec3 fxaa(vec2 uv)
{
    vec3 luma = vec3(0.299, 0.587, 0.114);
    vec3 m  = texture(texture0, uv).rgb;
    vec3 nw = texture(texture0, uv + vec2(-1.0, -1.0) * uTexel).rgb;
    vec3 ne = texture(texture0, uv + vec2( 1.0, -1.0) * uTexel).rgb;
    vec3 sw = texture(texture0, uv + vec2(-1.0,  1.0) * uTexel).rgb;
    vec3 se = texture(texture0, uv + vec2( 1.0,  1.0) * uTexel).rgb;

    float lm  = dot(m, luma);
    float lnw = dot(nw, luma);
    float lne = dot(ne, luma);
    float lsw = dot(sw, luma);
    float lse = dot(se, luma);

    float lmin = min(lm, min(min(lnw, lne), min(lsw, lse)));
    float lmax = max(lm, max(max(lnw, lne), max(lsw, lse)));
    if (lmax - lmin < max(0.0312, lmax * 0.125)) return m;

    vec2 dir = vec2(-((lnw + lne) - (lsw + lse)),
                     ((lnw + lsw) - (lne + lse)));
    float reduce = max((lnw + lne + lsw + lse) * 0.03125, 1.0 / 128.0);
    float rcp = 1.0 / (min(abs(dir.x), abs(dir.y)) + reduce);
    dir = clamp(dir * rcp, vec2(-8.0), vec2(8.0)) * uTexel;

    vec3 a = 0.5 * (texture(texture0, uv + dir * (1.0 / 3.0 - 0.5)).rgb +
                    texture(texture0, uv + dir * (2.0 / 3.0 - 0.5)).rgb);
    vec3 b = a * 0.5 + 0.25 * (texture(texture0, uv + dir * -0.5).rgb +
                               texture(texture0, uv + dir *  0.5).rgb);
    float lb = dot(b, luma);
    return (lb < lmin || lb > lmax) ? a : b;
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

vec3 bright_extract(vec3 c)
{
    float l = dot(c, vec3(0.2126, 0.7152, 0.0722));
    float k = smoothstep(0.76, 1.08, l);
    return c * k;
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
        // Ocho muestras en lugar de dieciseis. El bloom era el pase mas caro
        // del post: 16 taps a resolucion completa por cada pixel de pantalla.
        vec3 glow = vec3(0.0);
        const vec2 dirs[8] = vec2[8](
            vec2( 1.0,  0.0), vec2(-1.0,  0.0), vec2( 0.0,  1.0), vec2( 0.0, -1.0),
            vec2( 0.707,  0.707), vec2(-0.707,  0.707), vec2( 0.707, -0.707), vec2(-0.707, -0.707)
        );
        for (int i = 0; i < 8; ++i) {
            vec2 o = dirs[i] * uTexel * 6.5;
            glow += bright_extract(texture(texture0, clamp(uv + o, 0.001, 0.999)).rgb);
        }
        glow *= (1.0 / 8.0);
        col += glow * (0.48 * uBloom);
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
