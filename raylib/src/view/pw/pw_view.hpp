#pragma once
// Ajustes de dibujado derivados de la distancia de carga. Copiado de
// minimal3d (`view_settings.hpp`): la niebla y el plano lejano salen del
// mismo numero, asi que no pueden quedar incoherentes entre si.

#include <algorithm>
#include <cmath>

#include "view/pw/pw_config.hpp"

namespace su57 {
namespace pw {

struct ViewSettings {
    float distance = cfg::VIEW_DISTANCE_DEFAULT;
    float propsScale = 1.0f;
    // Lado del nodo mas pequeno del arbol, en metros. Con CHUNK_RES 20, un
    // nodo de 480 m tiene vertices cada 24 m: el detalle cercano.
    float minNode = cfg::MIN_NODE_SIZE;
    // Perspectiva aerea. Apagada, la niebla solo tapa el borde de la malla de
    // carga, que sigue haciendo falta para que no se vea el recorte.
    bool haze = true;

    // La niebla tapa todo un poco antes del borde del cuadrado de carga: en
    // el medio de un lado la distancia es `distance` y en las esquinas 1.41
    // veces mas, asi que con 0.92 el borde queda cubierto.
    float fogEnd() const { return distance * 0.92f; }
    // La bruma empieza bastante lejos: en minimal3d el mundo medía 6 km y un
    // 4 % de niebla era medio kilómetro, pero aquí serían casi 5 km de velo
    // sobre el relieve cercano. A un 12 % el detalle conserva su color y el
    // borde de la malla sigue cubierto.
    float fogStart() const {
        return haze ? std::max(1500.0f, distance * 0.12f) : distance * 0.80f;
    }

    // Plano lejano de la camara: cubre las esquinas con margen.
    float farPlane() const {
        return std::max(distance * 1.5f, cfg::MIN_FAR_PLANE);
    }
};

}  // namespace pw
}  // namespace su57
