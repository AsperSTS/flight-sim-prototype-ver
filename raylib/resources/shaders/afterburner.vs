#version 330

in vec3 vertexPosition;
in vec3 vertexNormal;

uniform mat4 mvp;
uniform mat4 matModel;
uniform mat4 matNormal;
uniform float time;
uniform float intensity;

out vec3 fragLocalPos;
out vec3 fragWorldPos;
out vec3 fragNormal;

void main()
{
    vec3 p = vertexPosition;
    float t = clamp(p.y, 0.0, 1.0);
    // Oscilacion supersonica de la capa de cizalladura del chorro
    float flutter = sin(time * 72.0 - t * 22.0) * 0.045 * t * (0.4 + 0.6 * intensity);
    float bulge   = sin(t * 28.0 - time * 55.0) * 0.035 * (1.0 - t) * intensity;
    p.xz *= (1.0 + flutter + bulge);

    fragLocalPos = vertexPosition;
    vec4 w = matModel * vec4(p, 1.0);
    fragWorldPos = w.xyz;
    fragNormal = normalize(mat3(matNormal) * vertexNormal);
    gl_Position = mvp * vec4(p, 1.0);
}
