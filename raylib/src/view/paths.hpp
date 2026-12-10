#pragma once
// Busqueda de la carpeta `resources/`.
//
// Estaba repetida en tres sitios (fuentes, iconos de mando y video de fondo)
// con la misma lista de rutas relativas. Al añadir la compilacion final, esa
// lista se queda corta: un `su57-sim.app` se lanza desde `/` y ninguna ruta
// relativa al directorio de trabajo encuentra nada. La carpeta del ejecutable
// si sirve, y es la unica que vale para un paquete.
#include <string>
#include <vector>

namespace su57 {

// Raices candidatas, en orden de preferencia. RESOURCES_PATH primero (ruta de
// compilacion), despues la del ejecutable, despues las relativas de siempre
// para lanzar desde raiz/raylib/build o desde raiz/.
std::vector<std::string> resource_roots();

// Ruta completa de `rel` ("ui/logo.png") en la primera raiz donde exista.
// Cadena vacia si no esta en ninguna: el llamador decide si es un error.
std::string resource_path(const std::string& rel);

}  // namespace su57
