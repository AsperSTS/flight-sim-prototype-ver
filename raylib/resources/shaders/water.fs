#version 330

#include "common/noise.glsl"
#include "common/fog.glsl"

// Fragment shader del agua mejorado:
//   - Dos capas de oleaje cruzadas para calcular normales perturbadas
//   - Reflejo especular solar (estela de brillo sobre el mar)
//   - Gradiente turquesa costero -> azul oceanico profundo + Fresnel Schlick
//   - Espuma animada en orillas y perspectiva aerea con dispersion solar

in vec3 fragWorldPos;
in float fragDepth;

uniform float time;
uniform vec3 lightColor;      // color y cantidad de luz del momento
uniform vec3 sunDir;          // direccion hacia el sol
uniform vec3 sunColor;        // color solar

out vec4 finalColor;

void main()
{
    if (fragDepth < 0.0) discard;

    vec2 wp = fragWorldPos.xz;
    float dist = distance(viewPos, fragWorldPos);
    float waveFade = 1.0 - smoothstep(1400.0, 9500.0, dist);
    float microFade = 1.0 - smoothstep(250.0, 2200.0, dist);

    // Tres trenes de olas cruzados (mar de fondo + oleaje medio + rizo fino)
    vec2 p1 = wp * 0.16 + vec2(time * 0.38, time * 0.24);
    vec2 p2 = wp * 0.42 + vec2(-time * 0.29, time * 0.48);
    vec2 p3 = wp * 1.15 + vec2(time * 0.72, -time * 0.61);
    float w1 = fbm(p1, 2);
    float w2 = fbm(p2, 2);
    float w3 = (microFade > 0.02) ? vnoise(p3) : 0.5;
    float ripple = w1 * 0.52 + w2 * 0.33 + w3 * 0.15;

    // Normal perturbada con anti-aliasing por distancia
    float w1x = vnoise(p1 + vec2(0.16, 0.0)) - w1;
    float w1z = vnoise(p1 + vec2(0.0, 0.16)) - w1;
    float w2x = vnoise(p2 + vec2(0.16, 0.0)) - w2;
    float w2z = vnoise(p2 + vec2(0.0, 0.16)) - w2;
    float w3x = (microFade > 0.02) ? (vnoise(p3 + vec2(0.14, 0.0)) - w3) * microFade * 0.45 : 0.0;
    float w3z = (microFade > 0.02) ? (vnoise(p3 + vec2(0.0, 0.14)) - w3) * microFade * 0.45 : 0.0;
    float amp = 0.34 * (0.22 + 0.78 * waveFade);
    vec3 N = normalize(vec3(-(w1x + w2x + w3x) * amp, 1.0, -(w1z + w2z + w3z) * amp));

    // Profundidad: turquesa caribeno en orillas -> azul oceanico profundo mar adentro
    float shallow = smoothstep(0.0, 4.0, fragDepth);
    float abyss   = smoothstep(2.5, 22.0, fragDepth);
    float swell   = vnoise(wp * 0.0055 + vec2(time * 0.016, -time * 0.011));
    vec3 waterCol = mix(vec3(0.14, 0.56, 0.62), vec3(0.045, 0.19, 0.34), shallow);
    waterCol = mix(waterCol, vec3(0.018, 0.085, 0.19), abyss);
    // Dispersion subsuperficial turquesa en crestas iluminadas
    vec3 L = normalize(sunDir);
    float sunVis = smoothstep(-0.04, 0.12, L.y);
    float crest = smoothstep(0.52, 0.78, ripple) * waveFade;
    waterCol += vec3(0.04, 0.16, 0.20) * crest * sunVis;
    waterCol *= (0.84 + 0.20 * ripple) * (0.86 + 0.28 * swell);

    // Reflejo Fresnel con gradiente real de cielo (horizonte luminoso -> cenit azul)
    vec3 V = normalize(viewPos - fragWorldPos);
    vec3 R = reflect(-V, N);
    float ndv = clamp(dot(N, V), 0.0, 1.0);
    float fresnel = 0.03 + 0.97 * pow(1.0 - ndv, 4.2);
    vec3 skyZenith = fogColor * vec3(0.52, 0.68, 1.05);
    vec3 skyRefl = mix(fogColor * 1.16, skyZenith, clamp(R.y * 1.35, 0.0, 1.0));
    vec3 color = mix(waterCol * lightColor, skyRefl, fresnel * 0.84);

    // Estela especular solar de doble lobulo (destellos nitidos + halo calido)
    vec3 H = normalize(L + V);
    float ndh = max(dot(N, H), 0.0);
    float glint = pow(ndh, 320.0) * 3.2 + pow(ndh, 36.0) * 0.32;
    color += sunColor * glint * sunVis;

    // Espuma blanca animada en rompientes costeras y crestas finas
    float shoreFoam = (1.0 - smoothstep(0.0, 0.55, fragDepth)) * (0.45 + 0.55 * smoothstep(0.32, 0.72, ripple));
    float whitecap  = smoothstep(0.74, 0.86, ripple) * waveFade * 0.22;
    color = mix(color, vec3(0.94, 0.97, 1.0) * lightColor, clamp(shoreFoam * 0.82 + whitecap, 0.0, 0.85));

    // Curva filmica suave
    color = (color * (2.51 * color + 0.03)) / (color * (2.43 * color + 0.59) + 0.14);
    float alpha = mix(0.68, 0.97, shallow);
    finalColor = vec4(applyAtmoFog(color, fragWorldPos, sunDir, sunColor), alpha);
}
