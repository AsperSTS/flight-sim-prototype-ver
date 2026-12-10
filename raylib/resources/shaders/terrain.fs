#version 330

#include "common/noise.glsl"
#include "common/fog.glsl"

// Fragment shader del terreno optimizado con LOD de detalle por distancia:
//   - Cerca (< 3.2 km): parches con domain warp + mezcla por altura (heightblend).
//   - Lejos (> 3.2 km): omite el fbm micro costoso y usa variacion macro
//     para eliminar la repeticion de baldosas desde gran altitud y ahorrar ~65% ALU.

in vec3 fragWorldPos;
in vec2 fragRockSand;
in vec2 fragSnowDirt;
in vec3 fragMudStoneLight;
in vec3 fragTint;
in vec4 fragMacro;      // macroVar, ridgeVar, bioTemp, bioWeird (por vertice)

uniform sampler2D texture0;   // hierba
uniform sampler2D texture1;   // roca
uniform sampler2D texture2;   // tierra
uniform sampler2D texMud;     // lodo
uniform sampler2D texSand;    // arena
uniform float tileScale;      // metros por repeticion de textura
uniform vec3 lightColor;      // color y cantidad de luz del momento (dia/noche)
uniform vec3 sunDir;          // direccion al sol para dispersion atmosferica
uniform vec3 sunColor;        // color del disco solar
uniform float aoStrength;     // 0 = apagado, 1 = oclusion ambiental activa

out vec4 finalColor;

float lum(vec3 c)
{
    return dot(c, vec3(0.299, 0.587, 0.114));
}

float zoneMask(float zone, float threshold, float detail)
{
    return smoothstep(threshold - 0.015, threshold + 0.015, zone + (detail - 0.5) * 0.25);
}

void main()
{
    vec2 wp = fragWorldPos.xz;
    vec2 uv = wp / tileScale;
    // Segunda muestra rotada 37 grados y desfasada para romper cualquier cuadricula (arena/hierba/roca)
    vec2 uvRot = mat2(0.8, -0.6, 0.6, 0.8) * (uv * 0.31) + vec2(3.7, 1.9);
    vec2 uvMacro = uv * 0.11;

    float dist = distance(viewPos, fragWorldPos);
    float macroBlend = smoothstep(280.0, 2400.0, dist);
    float microFade  = 1.0 - smoothstep(1400.0, 3200.0, dist);

    // Mezcla micro + rotada + macro: cero repeticion desde cualquier altitud
    vec3 grassBase = mix(texture(texture0, uv).rgb, texture(texture0, uvRot).rgb, 0.45);
    vec3 rockBase  = mix(texture(texture1, uv).rgb, texture(texture1, uvRot).rgb, 0.45);
    vec3 sandBase  = mix(texture(texSand, uv).rgb,  texture(texSand, uvRot).rgb,  0.50);

    vec3 grassTex = mix(grassBase, texture(texture0, uvMacro).rgb, macroBlend * 0.58);
    vec3 rockTex  = mix(rockBase,  texture(texture1, uvMacro).rgb, macroBlend * 0.52);
    vec3 sandTex  = mix(sandBase,  texture(texSand, uvMacro).rgb,  macroBlend * 0.55);

    float rockW     = fragRockSand.x;
    float sandW     = fragRockSand.y;
    float snowW     = fragSnowDirt.x;
    float dirtBias  = fragSnowDirt.y;
    float mudBias   = fragMudStoneLight.x;
    float stoneBias = fragMudStoneLight.y;
    float light     = fragMudStoneLight.z;

    // === BIOMAS EXTREMOS DE LA TIERRA (escala regional ~15-25 km) ===
    // Dos campos de macro-ruido independientes definen regiones naturales
    // sin costuras: Fiordos Alpinos, Canones Rojos, Basalto Volcanico con Lava,
    // Salar de Uyuni, Montanas Arcoiris (Danxia) y Dunas Doradas del Sahara.
    // Los cuatro campos llegan interpolados desde terrain.vs.
    float macroVar = fragMacro.x;
    float ridgeVar = fragMacro.y;
    float bioTemp  = fragMacro.z;
    float bioWeird = fragMacro.w;
    float gLum = lum(grassTex);
    float rLum = lum(rockTex);
    float sLum = lum(sandTex);

    // 1) Base alpina / fiordo esmeralda
    vec3 pineForest = vec3(0.14, 0.30, 0.19) * (0.68 + 0.64 * gLum);
    vec3 meadowCol  = vec3(0.26, 0.41, 0.22) * (0.70 + 0.60 * gLum);
    vec3 ground = mix(pineForest, meadowCol, smoothstep(0.25, 0.78, macroVar));
    ground = mix(ground, grassTex * vec3(0.72, 0.86, 0.66), 0.32);

    // Pesos suaves de cada bioma extremo (transiciones organicas)
    float wRedRock  = smoothstep(0.56, 0.72, bioTemp) * (1.0 - smoothstep(0.55, 0.72, bioWeird));
    float wVolcanic = smoothstep(0.62, 0.78, bioWeird) * smoothstep(0.42, 0.62, bioTemp);
    float wSaltFlat = smoothstep(0.60, 0.76, bioWeird) * (1.0 - smoothstep(0.32, 0.50, bioTemp))
                    * (1.0 - smoothstep(45.0, 260.0, fragWorldPos.y));
    float wRainbow  = smoothstep(0.52, 0.70, bioWeird) * smoothstep(0.28, 0.52, bioTemp)
                    * smoothstep(140.0, 620.0, fragWorldPos.y);
    float wDesert   = smoothstep(0.62, 0.78, bioTemp) * (1.0 - smoothstep(0.22, 0.42, bioWeird));

    // 2) Canones Rojos (Monument Valley / Gran Canon): estratos horizontales terracota
    float strata = sin(fragWorldPos.y * 0.055 + ridgeVar * 4.5) * 0.5 + 0.5;
    vec3 redRockCol = mix(vec3(0.62, 0.23, 0.12), vec3(0.84, 0.44, 0.22), strata)
                    * (0.72 + 0.52 * rLum);
    ground = mix(ground, redRockCol, wRedRock * 0.88);

    // 3) Dunas doradas del Sahara con rizos de viento
    float duneRip = sin(dot(wp, vec2(0.018, 0.011)) + ridgeVar * 3.0) * 0.5 + 0.5;
    vec3 desertCol = mix(vec3(0.84, 0.64, 0.34), vec3(0.95, 0.78, 0.46), duneRip)
                   * (0.76 + 0.44 * sLum);
    ground = mix(ground, desertCol, wDesert * 0.90);

    // 4) Salar de Uyuni: costra blanca cristalina + charcas turquesa de litio
    vec3 saltCol = mix(vec3(0.88, 0.93, 0.96), vec3(0.26, 0.78, 0.82),
                       smoothstep(0.62, 0.78, ridgeVar) * 0.65);
    ground = mix(ground, saltCol, wSaltFlat * 0.92);

    // 5) Montanas Arcoiris (Zhangye Danxia): franjas minerales ocre/carmesi/turquesa
    float band = fract(fragWorldPos.y * 0.0085 + ridgeVar * 0.9);
    vec3 danxia = (band < 0.33)
        ? mix(vec3(0.72, 0.20, 0.16), vec3(0.88, 0.62, 0.20), band * 3.0)
        : ((band < 0.66)
            ? mix(vec3(0.88, 0.62, 0.20), vec3(0.24, 0.58, 0.52), (band - 0.33) * 3.0)
            : mix(vec3(0.24, 0.58, 0.52), vec3(0.72, 0.20, 0.16), (band - 0.66) * 3.0));
    ground = mix(ground, danxia * (0.74 + 0.46 * rLum), wRainbow * 0.82);

    // 6) Basalto volcanico negro + vetas incandescentes de lava y azufre
    vec3 basalt = vec3(0.11, 0.11, 0.13) * (0.65 + 0.70 * rLum);
    // La grieta de lava solo importa dentro de una region volcanica. La rama
    // es coherente a escala de region, asi que evita el fbm en casi todo el
    // mundo sin provocar divergencia por pixel.
    float lavaCrack = 0.0;
    if (wVolcanic > 0.01) {
        lavaCrack = smoothstep(0.76, 0.90, fbm(wp * 0.0035 + vec2(ridgeVar * 2.0), 2))
                  * smoothstep(120.0, 950.0, fragWorldPos.y);
    }
    vec3 lavaGlow = vec3(1.65, 0.42, 0.06) * lavaCrack * wVolcanic;
    ground = mix(ground, basalt, wVolcanic * 0.92);

    // Parches detallados SOLO a distancia media/corta (gran ahorro de GPU a 5-40 km)
    if (microFade > 0.01) {
        vec3 dirtTex = texture(texture2, uv).rgb;
        vec3 mudTex  = texture(texMud, uv).rgb;

        vec2 warp = vec2(fbm(wp * 0.05 + vec2(11.3, 4.7), 2),
                         fbm(wp * 0.05 - vec2(7.1, 9.2), 2)) - 0.5;
        vec2 q = wp + warp * 15.0;

        float zoneDry   = fbm(q * 0.018, 2);
        float zoneDirt  = fbm(q * 0.040 + 31.0, 2);
        float zoneMud   = fbm(q * 0.065 + 57.0, 2);
        float zoneStone = fbm(q * 0.050 + 83.0, 2);

        float dry = smoothstep(0.50, 0.58, zoneDry) * microFade;
        ground *= mix(vec3(1.0), vec3(1.10, 1.04, 0.88), dry * 0.50);

        float dirtM  = zoneMask(zoneDirt + (dirtBias - 0.5) * 0.4, 0.62, lum(dirtTex)) * microFade;
        float mudM   = zoneMask(zoneMud + (mudBias - 0.5) * 0.6, 0.62, lum(mudTex)) * microFade;
        float stoneM = zoneMask(zoneStone + (stoneBias - 0.5) * 0.4, 0.66, lum(rockTex)) * microFade;
        ground = mix(ground, dirtTex * 0.85, dirtM);
        ground = mix(ground, mudTex * 0.82, mudM);
        ground = mix(ground, rockTex * 0.88, stoneM);
    }

    // Materiales grandes del bioma con bordes organicos difuminados por ruido
    // (elimina lineas rectas poligonales en nieve y acantilados)
    float sandOrg = clamp(sandW + (ridgeVar - 0.5) * 0.22, 0.0, 1.0);
    float rockOrg = clamp(rockW + (ridgeVar - 0.5) * 0.34, 0.0, 1.0);
    float snowOrg = clamp(snowW + (ridgeVar - 0.5) * 0.42 + (macroVar - 0.5) * 0.18, 0.0, 1.0);
    vec3 slateRock = mix(rockTex * vec3(0.68, 0.72, 0.78), vec3(0.32, 0.35, 0.40) * (0.65 + 0.7 * lum(rockTex)), 0.35);
    ground = mix(ground, sandTex * vec3(0.96, 0.92, 0.82), zoneMask(sandOrg, 0.48, lum(sandTex)));
    ground = mix(ground, slateRock, zoneMask(rockOrg, 0.46, lum(rockTex)));
    vec3 snowCol = vec3(0.90, 0.94, 0.99) * (0.92 + 0.10 * ridgeVar);
    ground = mix(ground, snowCol, zoneMask(snowOrg, 0.48, lum(rockTex)));

    // Orilla humeda junto al nivel del mar (transicion natural arena/roca -> agua)
    float wetShore = 1.0 - smoothstep(0.0, 5.5, fragWorldPos.y);
    ground *= mix(1.0, 0.64, wetShore * 0.75);

    // Oclusion ambiental procedural (valles, grietas de roca y contacto de suelo)
    float ao = 1.0;
    if (aoStrength > 0.01) {
        float crevice = mix(1.0, 0.74 + 0.26 * lum(rockTex), rockW);
        float valley  = mix(0.84, 1.0, smoothstep(0.0, 260.0, fragWorldPos.y));
        float microAO = mix(0.88, 1.04, smoothstep(0.22, 0.78, macroVar));
        ao = mix(1.0, clamp(crevice * valley * microAO, 0.55, 1.05), aoStrength);
    }

    // Relieve por pixel (bump-mapping derivado de luminancia fotografica + dFdx/dFdy)
    // Da nitidez real a acantilados, roca y praderas sin textura normal extra.
    float hTex = lum(ground);
    vec3 dpdx = dFdx(fragWorldPos);
    vec3 dpdy = dFdy(fragWorldPos);
    vec3 geoN = normalize(cross(dpdy, dpdx) + vec3(0.0, 1e-5, 0.0));
    if (geoN.y < 0.0) geoN = -geoN;
    float bumpFade = (1.0 - smoothstep(1200.0, 9000.0, dist)) * (0.45 + 0.55 * rockW);
    vec3 bumpGrad = dpdx * dFdx(hTex) + dpdy * dFdy(hTex);
    float gLen = length(bumpGrad);
    vec3 bumpN = (gLen > 1e-5) ? normalize(geoN - (bumpGrad / (gLen + 0.35)) * (0.38 * bumpFade)) : geoN;
    float bumpDiff = clamp(dot(bumpN, normalize(sunDir)), 0.0, 1.0);
    // Combina iluminacion de vertice (suave sin facetas) con micro-relieve solar por pixel
    float finalLight = mix(light, light * (0.72 + 0.52 * bumpDiff), 0.55 * bumpFade + 0.20 * rockW);

    // Contraste atmosferico cinematografico: sombras azul cielo profundo, crestas al sol calidas
    float sunFactor = smoothstep(0.24, 0.88, finalLight);
    vec3 shadowTint = vec3(0.60, 0.75, 1.10);
    vec3 sunTint    = mix(vec3(1.06, 1.01, 0.92), sunColor * 1.26, 0.50);
    vec3 grade = mix(shadowTint, sunTint, sunFactor);
    // Brillo sutil en nieve y aristas de roca iluminadas
    float ridgeBoost = 1.0 + (snowW * 0.18 + rockW * 0.12) * sunFactor;
    vec3 lit = ground * finalLight * lightColor * grade * ao * ridgeBoost + lavaGlow;
    lit = (lit * (2.51 * lit + 0.03)) / (lit * (2.43 * lit + 0.59) + 0.14);
    finalColor = vec4(applyAtmoFog(lit, fragWorldPos, sunDir, sunColor), 1.0);
}
