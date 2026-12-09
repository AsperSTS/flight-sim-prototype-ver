#version 330

// Vertex shader del agua.
// vertexTexCoord.x = profundidad (nivel del agua - suelo). Negativo = el suelo está encima.

in vec3 vertexPosition;
in vec2 vertexTexCoord;

uniform mat4 mvp;

out vec3 fragWorldPos;
out float fragDepth;

void main()
{
    fragWorldPos = vertexPosition;
    fragDepth = vertexTexCoord.x;
    gl_Position = mvp * vec4(vertexPosition, 1.0);
}
