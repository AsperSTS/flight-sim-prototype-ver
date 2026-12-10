#version 330

#include "common/fog.glsl"

in vec3 fragWorldPos;
in vec3 fragNormal;
in vec2 fragTexCoord;
in vec4 fragColor;

uniform sampler2D texture0;   // Albedo
uniform sampler2D texture1;   // Emissive (cockpit MFDs)
uniform vec4 colDiffuse;

uniform vec3 sunDir;          // Normalized direction TO sun (Raylib coords)
uniform vec3 sunColor;        // Direct sun RGB [0..1]
uniform vec3 skyColor;        // Hemisphere upper ambient RGB
uniform vec3 groundColor;     // Hemisphere lower bounce RGB
uniform int renderMode;       // 0=exterior, 1=canopy gold-ITO, 2=cockpit, 3=HUD glass
uniform float tintScale;      // 1.0 normal, 0.4 crashed
uniform float abGlow;         // 0..1 afterburner glow bounce on rear titanium/nozzles
uniform float aoStrength;     // 0..1 oclusion ambiental en cavidades y cabina
uniform float iblStrength;    // 0..1 reflejos ambientales IBL

out vec4 finalColor;

// Reflexion ambiental aproximada del cielo y horizonte (IBL ligero)
vec3 envReflection(vec3 R)
{
    float up = clamp(R.y, 0.0, 1.0);
    vec3 sky = mix(fogColor * 1.15, skyColor * 1.35, pow(up, 0.6));
    vec3 env = (R.y >= 0.0) ? sky : mix(fogColor * 0.65, groundColor * 0.85, clamp(-R.y * 2.5, 0.0, 1.0));
    float sunRefl = pow(max(dot(R, normalize(sunDir)), 0.0), 48.0);
    return env + sunColor * sunRefl * 0.9;
}

void main()
{
    vec3 N = normalize(fragNormal);
    vec3 V = normalize(viewPos - fragWorldPos);
    vec3 L = normalize(sunDir);
    vec3 H = normalize(L + V);
    vec3 R = reflect(-V, N);

    float ndl = max(dot(N, L), 0.0);
    float ndh = max(dot(N, H), 0.0);
    float ndv = max(dot(N, V), 0.0);
    float fresnel = pow(1.0 - ndv, 4.0);

    // Mode 1: Translucent Gold-ITO Stealth Canopy Glass with live IBL sky reflection
    if (renderMode == 1) {
        vec3 goldBase = vec3(0.74, 0.56, 0.22);
        vec3 refl = envReflection(R);
        vec3 goldRefl = mix(refl, goldBase * (0.65 + 0.55 * refl), 0.58);
        float spec = pow(ndh, 140.0) * 1.85;
        vec3 col = goldBase * (0.20 + 0.35 * ndl) * sunColor
                 + goldRefl * (0.45 + 0.85 * fresnel)
                 + sunColor * spec;
        col *= tintScale;
        col = applyFog(col, fragWorldPos);
        float alpha = clamp(0.30 + 0.56 * fresnel + spec * 0.30, 0.24, 0.92);
        finalColor = vec4(col, alpha);
        return;
    }

    // Mode 3: Translucent HUD Combiner Glass
    if (renderMode == 3) {
        vec3 refl = envReflection(R);
        vec3 hudCol = vec3(0.12, 0.90, 0.62) * (0.36 + 0.78 * fresnel)
                    + refl * (0.14 + 0.24 * fresnel)
                    + sunColor * pow(ndh, 160.0) * 0.65;
        float alpha = clamp(0.09 + 0.28 * fresnel, 0.08, 0.42);
        finalColor = vec4(hudCol, alpha);
        return;
    }

    vec4 tex = texture(texture0, fragTexCoord);
    vec3 albedo = tex.rgb * colDiffuse.rgb;

    float hemi = N.y * 0.5 + 0.5;
    vec3 ambient = mix(groundColor, skyColor, hemi);

    // Mode 2: 3D Cockpit Interior (PBR por material: metal, optica, pintura mate, AO y IBL)
    if (renderMode == 2) {
        vec3 emi = texture(texture1, fragTexCoord).rgb;
        bool isCockpitMetal = (fragTexCoord.x >= 0.50 && fragTexCoord.x < 0.68 && fragTexCoord.y < 0.50);
        bool isCockpitOptic = (fragTexCoord.x >= 0.84 && fragTexCoord.y < 0.18);
        bool isCockpitFabric = (fragTexCoord.x >= 0.68 && fragTexCoord.x < 0.84 && fragTexCoord.y >= 0.25 && fragTexCoord.y < 0.50);

        float metallic  = isCockpitMetal ? 0.78 : (isCockpitOptic ? 0.35 : 0.08);
        float shininess = isCockpitOptic ? 128.0 : (isCockpitMetal ? 68.0 : (isCockpitFabric ? 12.0 : 34.0));
        float specStr   = isCockpitOptic ? 1.35 : (isCockpitMetal ? 0.92 : (isCockpitFabric ? 0.06 : 0.24));

        // Oclusion ambiental de cavidades: mas sombra bajo la visera, huecos y suelo
        float cavAO = mix(1.0, 0.56 + 0.44 * smoothstep(-0.25, 0.65, N.y), aoStrength);
        vec3 mfdBounce = vec3(0.025, 0.115, 0.095) * (0.40 + 0.60 * (1.0 - hemi));
        vec3 specTint = mix(vec3(1.0), albedo * 1.45, metallic);

        vec3 diff = albedo * (1.0 - 0.38 * metallic) * (ambient * 0.58 * cavAO + sunColor * ndl * 0.78 + mfdBounce);
        vec3 spec = sunColor * specTint * pow(ndh, shininess) * specStr * (0.25 + 0.75 * ndl);
        vec3 ibl  = envReflection(R) * specTint * (metallic * 0.48 + fresnel * (0.14 + 0.42 * metallic + (isCockpitOptic ? 0.55 : 0.0))) * iblStrength * cavAO;
        // Rim sutil en aristas biseladas de botones, arcos y palanca para mayor volumen 3D
        vec3 rim  = skyColor * pow(1.0 - ndv, 3.6) * (0.06 + 0.12 * hemi) * cavAO;

        vec3 lit = (diff + spec + ibl + rim) * tintScale;
        // Curva filmica suave sobre la luz reflejada, manteniendo emisivos MFD/LED nitidos
        lit = (lit * (2.51 * lit + 0.03)) / (lit * (2.43 * lit + 0.59) + 0.14);
        finalColor = vec4(lit + emi * 1.48 * tintScale, 1.0);
        return;
    }

    // Mode 0: Exterior Stealth Airframe with IBL metallic reflections, cavity AO & nozzle glow
    bool isTitanium = (fragTexCoord.x > 0.735 && fragTexCoord.y > 0.35 && fragTexCoord.y < 0.67);
    bool isSteel    = (fragTexCoord.x > 0.855 && fragTexCoord.y < 0.18);
    float metallic  = isTitanium ? 0.78 : (isSteel ? 0.68 : 0.16);
    float shininess = isTitanium ? 68.0 : (isSteel ? 52.0 : 28.0);
    float specStr   = isTitanium ? 0.95 : (isSteel ? 0.75 : 0.26);

    // AO exterior: oscurece vientre, tomas de aire y uniones bajo las alas
    float extAO = mix(1.0, 0.64 + 0.36 * smoothstep(-0.35, 0.55, N.y), aoStrength);
    vec3 diff = albedo * (1.0 - 0.42 * metallic) * (ambient * 0.48 * extAO + sunColor * ndl * 1.22);
    vec3 specTint = mix(vec3(1.0), albedo * 1.48, metallic);
    vec3 spec = sunColor * specTint * pow(ndh, shininess) * (specStr * 1.25) * (0.20 + 0.80 * ndl);
    vec3 ibl  = envReflection(R) * specTint * (metallic * 0.52 + fresnel * (0.24 + 0.42 * metallic)) * iblStrength;
    // Rim atmosferico del cielo en bordes del fuselaje y alas (silueta mas tridimensional)
    vec3 rim  = skyColor * pow(1.0 - ndv, 3.2) * (0.14 + 0.24 * hemi) * extAO;

    // Resplandor incandescente dentro y alrededor de las toberas al dar postcombustion
    vec3 exhaustBounce = vec3(0.0);
    if (isTitanium && abGlow > 0.01) {
        float lip = smoothstep(0.82, 0.98, fragTexCoord.x);
        exhaustBounce = vec3(1.0, 0.48, 0.14) * abGlow * (0.28 + 1.35 * lip);
    }

    vec3 col = (diff + spec + ibl + rim + exhaustBounce) * tintScale;
    // Curva filmica suave: realza contraste y brillo metalico sin quemar blancos
    col = (col * (2.51 * col + 0.03)) / (col * (2.43 * col + 0.59) + 0.14);
    col = applyFog(col, fragWorldPos);
    finalColor = vec4(col, 1.0);
}
