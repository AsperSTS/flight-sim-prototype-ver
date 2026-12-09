// Perspectiva aerea atmosferica compartida por terreno, agua, props y avion.
// Se incluye con:  #include "common/fog.glsl"
//
// Combina densidad atmosferica suave con atenuacion por altura (el aire es mas
// denso en los valles y mas limpio en cumbres altas) y dispersion solar opcional.

uniform vec3 viewPos;    // posicion de la camara
uniform vec3 fogColor;   // color del horizonte
uniform float fogStart;  // distancia donde empieza la bruma
uniform float fogEnd;    // distancia donde el horizonte tapa el terreno

vec3 applyFog(vec3 color, vec3 worldPos)
{
    float d = distance(viewPos, worldPos);
    float span = max(fogEnd - fogStart, 1.0);
    float t = clamp((d - fogStart) / span, 0.0, 1.0);
    // Curva suave exponencial + ligera bruma de valle (mas limpia en cumbres altas)
    float hFade = exp(-max(worldPos.y, 0.0) * 0.00028);
    float f = 1.0 - exp(-t * t * (2.6 + 1.1 * hFade));
    f = clamp(mix(f, 1.0, smoothstep(0.86, 1.0, t)), 0.0, 1.0);
    return mix(color, fogColor, f);
}

vec3 applyAtmoFog(vec3 color, vec3 worldPos, vec3 sunDir, vec3 sunColor)
{
    vec3 delta = worldPos - viewPos;
    float d = length(delta);
    float span = max(fogEnd - fogStart, 1.0);
    float t = clamp((d - fogStart) / span, 0.0, 1.0);

    float hFade = exp(-max(worldPos.y, 0.0) * 0.00028);
    float f = 1.0 - exp(-t * t * (2.5 + 1.15 * hFade));
    f = clamp(mix(f, 1.0, smoothstep(0.86, 1.0, t)), 0.0, 1.0);

    // Dispersion solar (Mie inscatter): calido hacia el sol, azulado lejos
    vec3 vdir = delta / max(d, 0.001);
    float sunAmt = max(dot(vdir, normalize(sunDir)), 0.0);
    vec3 haze = mix(fogColor, mix(fogColor, sunColor, 0.55), pow(sunAmt, 5.0) * 0.45);
    return mix(color, haze, f);
}
