#version 330

#include "common/noise.glsl"

// Cupula celeste 3D fisica (Rayleigh + Mie + cirros altos):
//   - Rueda y cabecea de verdad con el avion (horizonte 3D real)
//   - Halo solar Mie calido al amanecer/atardecer y cenit azul profundo en altura
//   - Cirros tenues a gran altitud para dar escala al cielo

in vec3 fragDir;

uniform vec3 sunDir;       // direccion normalizada hacia el sol (Raylib)
uniform vec3 sunColor;     // color del sol en [0,1]
uniform vec3 zenithColor;  // color del cenit en [0,1]
uniform vec3 horizonColor; // color del horizonte en [0,1]
uniform float daylight;    // 0 noche .. 1 dia
uniform float overcast;    // 0 despejado .. 1 cubierto
uniform float time;        // [s] deriva lenta de cirros

out vec4 finalColor;

void main()
{
    vec3 d = normalize(fragDir);
    float y = clamp(d.y, 0.0, 1.0);

    // Gradiente Rayleigh fisico del horizonte al cenit (azul cobalto profundo arriba)
    float curve = pow(y, 0.48);
    vec3 sky = mix(horizonColor * 1.04, zenithColor * vec3(0.92, 0.96, 1.08), curve);

    // Banda luminosa rasante del horizonte (calima atmosferica realista)
    float hBand = exp(-abs(d.y) * 11.5);
    sky = mix(sky, horizonColor * 1.18, hBand * 0.52);

    // Bajo el horizonte: degradado hacia bruma oscura para evitar cortes
    if (d.y < 0.0) {
        sky = mix(horizonColor, horizonColor * 0.40, clamp(-d.y * 4.0, 0.0, 1.0));
    }

    // Dispersion Mie alrededor del sol (aureola calida + corona + disco solar)
    vec3 L = normalize(sunDir);
    float cosTheta = max(dot(d, L), 0.0);
    float sunVis = smoothstep(-0.08, 0.12, L.y) * (1.0 - overcast * 0.72);
    float mieWide  = pow(cosTheta, 5.0) * 0.42;
    float mieMid   = pow(cosTheta, 28.0) * 0.48;
    float mieTight = pow(cosTheta, 128.0) * 0.95;
    float sunDisc  = smoothstep(0.9990, 0.99965, cosTheta) * 2.8;
    sky += sunColor * (mieWide + mieMid + mieTight + sunDisc) * sunVis;

    // Capa de nubes volumetricas (estratocumulos con borde plateado solar + cirros)
    if (d.y > 0.025) {
        float proj = 1.0 / (d.y + 0.14);
        // 1) Cirros altos suaves
        vec2 cUV = d.xz * proj * 0.95 + vec2(time * 0.0035, time * 0.0018);
        float c1 = fbm(cUV, 3);
        float c2 = fbm(cUV * 2.4 + vec2(4.1, -2.7), 2);
        float cirrus = smoothstep(0.54, 0.80, c1 * 0.7 + c2 * 0.3)
                     * smoothstep(0.03, 0.20, d.y) * (1.0 - smoothstep(0.68, 0.98, d.y));
        vec3 cirrusCol = mix(vec3(0.84, 0.88, 0.95) * (0.24 + 0.76 * daylight),
                             sunColor * 1.25, pow(cosTheta, 3.0) * 0.70 * sunVis);
        sky = mix(sky, cirrusCol, cirrus * (0.30 + 0.25 * overcast));

        // 2) Cumulos medios iluminados (sombra azulada abajo + cresta blanca/dorada al sol)
        vec2 mUV = d.xz * proj * 0.46 + vec2(time * 0.007, -time * 0.004);
        float mBase = fbm(mUV, 3);
        float mDet  = fbm(mUV * 2.8 + vec2(-3.2, 6.4), 2);
        float cov   = mix(0.56, 0.34, overcast);
        float dens  = smoothstep(cov, cov + 0.24, mBase * 0.72 + mDet * 0.28);
        float elevFade = smoothstep(0.025, 0.14, d.y) * (1.0 - smoothstep(0.75, 0.99, d.y));
        dens *= elevFade;
        if (dens > 0.01) {
            // Muestreo desplazado hacia el sol para simular grosor volumetrico y sombra propia
            vec2 sunStep = L.xz * 0.065;
            float litSample = fbm(mUV + sunStep, 2);
            float selfLit = clamp((mBase - litSample) * 2.6 + 0.58, 0.18, 1.0);
            float silverLining = pow(cosTheta, 6.0) * (1.0 - dens * 0.65) * 0.95 * sunVis;
            vec3 cloudDark  = mix(horizonColor * 0.68, vec3(0.46, 0.54, 0.66), 0.55) * (0.22 + 0.78 * daylight);
            vec3 cloudLight = mix(vec3(0.96, 0.97, 1.0), sunColor * 1.18, 0.35) * (0.26 + 0.74 * daylight);
            vec3 cloudCol   = mix(cloudDark, cloudLight, selfLit) + sunColor * silverLining;
            // Mezcla suave con el horizonte para perspectiva aerea realista
            cloudCol = mix(horizonColor * 1.04, cloudCol, smoothstep(0.025, 0.18, d.y));
            sky = mix(sky, cloudCol, dens * (0.58 + 0.32 * overcast));
        }
    }

    // Cielo cubierto: dispersion Mie neutra
    if (overcast > 0.01) {
        vec3 ovCol = vec3(0.16 + 0.56 * daylight) * vec3(0.95, 0.97, 1.02);
        sky = mix(sky, ovCol, overcast * 0.72);
    }

    // Curva filmica suave en cielo para evitar bandas duras cerca del sol
    sky = (sky * (2.51 * sky + 0.03)) / (sky * (2.43 * sky + 0.59) + 0.14);
    finalColor = vec4(sky, 1.0);
}
