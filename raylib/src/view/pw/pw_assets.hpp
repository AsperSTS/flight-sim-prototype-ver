#pragma once

// Assets: archivos que el juego lee en tiempo de ejecución (shaders, configuración).
//
// Carpeta assets/:
//   shaders/   código GLSL (.vs vertex, .fs fragment, common/*.glsl compartido)
//   config/    archivos .ini con los parámetros de ajuste
//
// Dónde busca la carpeta (el primero que exista):
//   1. La ruta de la carpeta de fuentes, que CMake guarda al compilar (MINIMAL3D_ASSET_DIR).
//      Así, editas un shader y reinicias el juego sin recompilar ni copiar nada.
//   2. assets/ junto al ejecutable (CMake la copia ahí al compilar). Sirve si mueves el programa.
//   3. assets/ y minimal3d/assets/ dentro de la carpeta desde donde se ejecuta.

#include "raylib.h"

#include <string>

namespace su57 {
namespace pw {

namespace assets {

// Ruta de la carpeta assets/. Si no existe, escribe el error y cierra el programa.
const std::string& root();

// Lee un archivo de texto de assets/ (ruta relativa, por ejemplo "config/settings.ini").
// Devuelve false si no existe.
bool readText(const std::string& relPath, std::string& out);

// Igual que readText, pero si no existe escribe el error y cierra el programa.
// Úsalo para archivos sin los que el juego no puede funcionar (shaders).
std::string requireText(const std::string& relPath);

// Lee un shader y expande las líneas  #include "ruta"  con el contenido del archivo.
// Las rutas del include son relativas a assets/shaders/. Los includes pueden anidarse.
std::string shaderSource(const std::string& relPath);

// Carga shaders/<name>.vs y shaders/<name>.fs.
// Si el shader no compila, raylib lo avisa en la consola y aquí además se guarda el código
// ya expandido (con los includes) junto al ejecutable, para ver el error en contexto.
Shader loadShader(const std::string& name);

}  // namespace assets

}  // namespace pw
}  // namespace su57
