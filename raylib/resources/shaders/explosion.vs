#version 330

// Vertex shader de bola de fuego volumetrica con desplazamiento 3D turbulento

in vec3 vertexPosition;
in vec3 vertexNormal;

uniform mat4 mvp;
uniform mat4 matModel;
uniform mat4 matNormal;
uniform float time;
uniform float progress;   // 0 = detonacion, 1 = disipacion

out vec3 fragLocalDir;
out vec3 fragWorldPos;
out vec3 fragNormal;
out float fragDisp;

float hash31(vec3 p) {
    p = fract(p * 0.1031);
    p += dot(p, p.yzx + 33.33);
    return fract((p.x + p.y) * p.z);
}

float n3(vec3 p) {
    vec3 i = floor(p);
    vec3 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float n000 = hash31(i + vec3(0,0,0));
    float n100 = hash31(i + vec3(1,0,0));
    float n010 = hash31(i + vec3(0,1,0));
    float n110 = hash31(i + vec3(1,1,0));
    float n001 = hash31(i + vec3(0,0,1));
    float n101 = hash31(i + vec3(1,0,1));
    float n011 = hash31(i + vec3(0,1,1));
    float n111 = hash31(i + vec3(1,1,1));
    float nx00 = mix(n000, n100, f.x);
    float nx10 = mix(n010, n110, f.x);
    float nx01 = mix(n001, n101, f.x);
    float nx11 = mix(n011, n111, f.x);
    return mix(mix(nx00, nx10, f.y), mix(nx01, nx11, f.y), f.z);
}

void main()
{
    vec3 dir = normalize(vertexPosition);
    vec3 q = dir * 2.8 + vec3(0.0, -time * 1.4, time * 0.7);
    float billow = n3(q) * 0.65 + n3(q * 2.1 + 4.3) * 0.35;
    float disp = (billow - 0.35) * (0.28 + 0.32 * progress);
    vec3 displaced = vertexPosition + dir * disp;

    fragLocalDir = dir;
    fragDisp = billow;
    vec4 w = matModel * vec4(displaced, 1.0);
    fragWorldPos = w.xyz;
    fragNormal = normalize(mat3(matNormal) * vertexNormal);
    gl_Position = mvp * vec4(displaced, 1.0);
}
