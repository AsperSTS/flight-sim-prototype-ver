#version 330

// Bloom a media resolucion.
//
// Modo 0: extrae los brillos de la escena (bright pass) mientras reduce a la
// mitad. Modo 1: blur gaussiano separable de 5 taps. Se hace a 1/2 de
// resolucion, asi el coste por pixel es la cuarta parte y el halo es mas
// suave que muestrear 8 veces la escena a pantalla completa.

in vec2 fragTexCoord;
in vec4 fragColor;

uniform sampler2D texture0;
uniform vec4 colDiffuse;
uniform int uMode;      // 0 = bright pass, 1 = blur
uniform vec2 uTexel;    // direccion del blur * 1/tamano

out vec4 finalColor;

void main()
{
    vec3 c;
    if (uMode == 0) {
        c = texture(texture0, fragTexCoord).rgb;
        float l = dot(c, vec3(0.2126, 0.7152, 0.0722));
        c *= smoothstep(0.82, 1.10, l);
    } else {
        c  = texture(texture0, fragTexCoord).rgb * 0.227027;
        c += texture(texture0, fragTexCoord + uTexel * 1.384615).rgb * 0.316216;
        c += texture(texture0, fragTexCoord - uTexel * 1.384615).rgb * 0.316216;
        c += texture(texture0, fragTexCoord + uTexel * 3.230769).rgb * 0.070270;
        c += texture(texture0, fragTexCoord - uTexel * 3.230769).rgb * 0.070270;
    }
    finalColor = vec4(c, 1.0) * colDiffuse * fragColor;
}
