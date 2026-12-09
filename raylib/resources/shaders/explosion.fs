#version 330

// Fragment shader de explosion con radiacion de cuerpo negro (blackbody)
// Nucleo blanco incandescente -> amarillo fundido -> naranja -> rojo -> humo negro

in vec3 fragLocalDir;
in vec3 fragWorldPos;
in vec3 fragNormal;
in float fragDisp;

uniform vec3 viewPos;
uniform float time;
uniform float progress;   // 0 = detonacion, 1 = humo final

out vec4 finalColor;

vec3 blackbody(float temp) {
    vec3 c0 = vec3(0.08, 0.07, 0.07);  // humo oscuro
    vec3 c1 = vec3(0.75, 0.14, 0.02);  // brasa roja
    vec3 c2 = vec3(1.00, 0.48, 0.06);  // fuego naranja
    vec3 c3 = vec3(1.00, 0.88, 0.42);  // amarillo fundido
    vec3 c4 = vec3(1.00, 0.99, 0.95);  // nucleo blanco cegador
    vec3 col = mix(c0, c1, smoothstep(0.08, 0.28, temp));
    col = mix(col, c2, smoothstep(0.28, 0.52, temp));
    col = mix(col, c3, smoothstep(0.52, 0.78, temp));
    col = mix(col, c4, smoothstep(0.78, 0.98, temp));
    return col;
}

void main()
{
    vec3 N = normalize(fragNormal);
    vec3 V = normalize(viewPos - fragWorldPos);
    float ndv = abs(dot(N, V));

    // Grietas ardientes en los valles del humo (fragDisp bajo = nucleo interior visible)
    float cracks = 1.0 - smoothstep(0.28, 0.72, fragDisp);
    float cool   = pow(clamp(1.0 - progress, 0.0, 1.0), 0.75);
    float temp   = clamp(cool * (0.55 + 0.65 * ndv + 0.55 * cracks) - progress * 0.25, 0.0, 1.0);

    vec3 col = blackbody(temp) * (1.0 + 1.35 * temp * cool);
    float alpha = clamp((1.0 - smoothstep(0.65, 1.0, progress)) * (0.45 + 0.55 * pow(ndv, 0.55)), 0.0, 0.96);
    finalColor = vec4(col, alpha);
}
