#version 330

// Vertex shader de los props.
// Los props llevan la luz horneada en el color de cada vértice (ver src/mesh_builder.cpp).
// El alfa del color no es transparencia: guarda cuánto se mueve el vértice con el viento
// (255 = rígido, 0 = suelto). Así el césped se mece y los troncos no se mueven.
// matModel lo pone raylib en DrawMesh.

in vec3 vertexPosition;
in vec4 vertexColor;

uniform mat4 mvp;
uniform mat4 matModel;
uniform float windTime;

out vec3 fragWorldPos;
out vec4 fragColor;

void main()
{
    float flex = 1.0 - vertexColor.a;

    // La fase depende de la posición: cada mata de hierba se mueve a su ritmo.
    vec3 world = (matModel * vec4(vertexPosition, 1.0)).xyz;
    float phase = world.x * 0.35 + world.z * 0.27;
    float gust = 0.6 + 0.4 * sin(windTime * 0.5 + phase * 0.1);
    float sway = (sin(windTime * 1.9 + phase) + 0.35 * sin(windTime * 3.7 + phase * 1.7)) * gust;

    vec3 p = vertexPosition;
    p.x += sway * flex * 0.10;
    p.z += sway * flex * 0.06;

    fragWorldPos = (matModel * vec4(p, 1.0)).xyz;
    fragColor = vertexColor;
    gl_Position = mvp * vec4(p, 1.0);
}
