#version 330

#include "common/fog.glsl"

// Fragment shader de los props: el color ya trae la luz. Solo se aplica la niebla.

in vec3 fragWorldPos;
in vec4 fragColor;

uniform vec3 lightColor;   // color y cantidad de luz del momento

out vec4 finalColor;

void main()
{
    finalColor = vec4(applyFog(fragColor.rgb * lightColor, fragWorldPos), 1.0);
}
