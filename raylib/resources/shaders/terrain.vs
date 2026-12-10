#version 330

// Vertex shader del terreno.
//
// Atributos por vértice (los rellena src/terrain.cpp):
//   vertexTexCoord  : x = roca, y = arena
//   vertexTexCoord2 : x = nieve, y = sesgo de tierra
//   vertexTangent   : x = sesgo de lodo, y = sesgo de piedra, z = luz
//   vertexColor     : tono del césped del bioma, dividido entre 1.5 (un byte no pasa de 1.0)
//
// El ruido de macro-bioma se calcula AQUI, por vertice, y no por pixel. Es de
// escala regional (cientos de metros a kilometros); interpolar entre vertices
// no se nota y ahorra cuatro fbm por cada pixel de terreno.

#include "common/noise.glsl"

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
out vec4 fragMacro;      // macroVar, ridgeVar, bioTemp, bioWeird

void main()
{
    fragWorldPos = vertexPosition;   // la malla ya está en coordenadas de mundo
    fragRockSand = vertexTexCoord;
    fragSnowDirt = vertexTexCoord2;
    fragMudStoneLight = vertexTangent.xyz;
    fragTint = vertexColor.rgb * 1.5;

    vec2 wp = vertexPosition.xz;
    fragMacro = vec4(vnoise(wp * 0.0022),
                     fbm(wp * 0.009, 2),
                     fbm(wp * 0.000088 + vec2(4.2, -3.1), 2),
                     fbm(wp * 0.000082 + vec2(-9.7, 6.4), 2));

    gl_Position = mvp * vec4(vertexPosition, 1.0);
}
