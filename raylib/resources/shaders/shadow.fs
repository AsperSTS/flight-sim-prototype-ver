#version 330

// Sombra plana del avion: el modelo se aplana sobre el suelo en el vertex
// stage con una matriz de proyeccion y aqui solo se pinta negro translucido.

in vec2 fragTexCoord;
in vec4 fragColor;

uniform vec4 colDiffuse;

out vec4 finalColor;

void main()
{
    finalColor = vec4(0.0, 0.0, 0.0, 0.42) * colDiffuse * fragColor;
}
