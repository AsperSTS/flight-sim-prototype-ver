#version 330

// Shader de postcombustion supersonica con diamantes de Mach y turbulencia:
//   - Visible desde cualquier angulo (chase cam trasera y perfiles)
//   - Nucleo ionizado azul-violeta con 6 diamantes de choque blancos brillantes
//   - Manto exterior turbulento dorado-naranja con pulsacion de flujo

in vec3 fragLocalPos;
in vec3 fragWorldPos;
in vec3 fragNormal;

uniform vec3 viewPos;
uniform float time;
uniform float intensity;   // 0..1 intensidad de postcombustion
uniform float layer;       // 0 = manto exterior naranja, 1 = nucleo azul con diamantes de Mach

out vec4 finalColor;

float hash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float vnoise2(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + vec2(1.0, 0.0));
    float c = hash21(i + vec2(0.0, 1.0));
    float d = hash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

void main()
{
    float t = clamp(fragLocalPos.y, 0.0, 1.0);
    float ang = atan(fragLocalPos.z, fragLocalPos.x);

    vec3 N = normalize(fragNormal);
    vec3 V = normalize(viewPos - fragWorldPos);
    float ndv = abs(dot(N, V));
    float edge = mix(0.58, 1.0, pow(ndv, 0.65));

    float head = smoothstep(0.0, 0.03, t);
    float tail = pow(1.0 - t, layer > 0.5 ? 1.05 : 1.35);

    // Turbulencia supersonica deslizandose hacia atras
    float turb = vnoise2(vec2(ang * 2.2, t * 7.5 - time * 26.0)) * 0.65
               + vnoise2(vec2(ang * 4.8, t * 16.0 - time * 48.0)) * 0.35;

    // 6 diamantes de choque de Mach nitidos (ondas estacionarias pulsantes)
    float shockPhase = t * 34.0 - time * 42.0;
    float diamonds = pow(0.5 + 0.5 * cos(shockPhase), 4.0) * (1.0 - t * 0.55);
    float flicker  = 0.88 + 0.12 * sin(time * 95.0 + t * 18.0);

    vec3 col;
    float alpha;
    if (layer > 0.5) {
        vec3 whiteHot = vec3(1.00, 0.98, 1.00);
        vec3 ionBlue  = vec3(0.32, 0.64, 1.00);
        vec3 violet   = vec3(0.58, 0.42, 1.00);
        vec3 tipGold  = vec3(1.00, 0.72, 0.28);
        col = mix(whiteHot, ionBlue, smoothstep(0.03, 0.32, t));
        col = mix(col, violet, smoothstep(0.32, 0.62, t) * 0.55);
        col = mix(col, tipGold, smoothstep(0.58, 0.98, t));
        // Diamantes de choque incandescentes
        col += vec3(0.95, 0.96, 1.00) * diamonds * 2.35;
        alpha = head * tail * edge * (0.82 + 0.65 * diamonds) * (0.80 + 0.25 * turb) * intensity * flicker;
    } else {
        vec3 throat = vec3(1.00, 0.82, 0.42);
        vec3 flame  = vec3(1.00, 0.44, 0.08);
        vec3 deep   = vec3(0.92, 0.20, 0.03);
        col = mix(throat, flame, smoothstep(0.0, 0.35, t));
        col = mix(col, deep, smoothstep(0.38, 1.0, t));
        col += vec3(1.00, 0.86, 0.52) * diamonds * 0.75;
        col *= (0.78 + 0.44 * turb);
        alpha = head * tail * edge * (0.72 + 0.38 * diamonds) * (0.72 + 0.35 * turb) * intensity * flicker;
    }

    finalColor = vec4(col * (1.45 + 0.75 * intensity), clamp(alpha, 0.0, 0.98));
}
