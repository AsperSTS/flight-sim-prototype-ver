#version 330

// Vertex shader del terreno.
//
// Atributos por vértice (los rellena src/terrain.cpp):
//   vertexTexCoord  : x = roca, y = arena
//   vertexTexCoord2 : x = nieve, y = sesgo de tierra
//   vertexTangent   : x = sesgo de lodo, y = sesgo de piedra, z = luz
//   vertexColor     : tono del césped del bioma, dividido entre 1.5 (un byte no pasa de 1.0)

in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec2 vertexTexCoord2;
in vec4 vertexTangent;
in vec4 vertexColor;

uniform mat4 mvp;

out vec3 fragWorldPos;
out vec2 fragRockSand;
out vec2 fragSnowDirt;
out vec3 fragMudStoneLight;
out vec3 fragTint;

void main()
{
    fragWorldPos = vertexPosition;   // la malla ya está en coordenadas de mundo
    fragRockSand = vertexTexCoord;
    fragSnowDirt = vertexTexCoord2;
    fragMudStoneLight = vertexTangent.xyz;
    fragTint = vertexColor.rgb * 1.5;
    gl_Position = mvp * vec4(vertexPosition, 1.0);
}
