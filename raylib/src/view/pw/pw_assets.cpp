#include "view/pw/pw_assets.hpp"

#include "rlgl.h"

#include <cstdlib>
#include <fstream>
#include <sstream>

namespace su57 {
namespace pw {

namespace assets {
namespace {

// CMake define RESOURCES_PATH apuntando a la carpeta resources/ del proyecto.
// Asi los shaders se leen de la fuente y editarlos no exige recompilar.
#ifdef RESOURCES_PATH
const char* const COMPILED_DIR = RESOURCES_PATH;
#else
const char* const COMPILED_DIR = "";
#endif

// Escribe un error y cierra el programa. Los assets obligatorios no tienen alternativa.
[[noreturn]] void fatal(const std::string& message)
{
    TraceLog(LOG_ERROR, "ASSETS: %s", message.c_str());
    std::exit(1);
}

// Quita espacios al principio y al final.
std::string trim(const std::string& s)
{
    const size_t a = s.find_first_not_of(" \t\r");
    if (a == std::string::npos) return "";
    const size_t b = s.find_last_not_of(" \t\r");
    return s.substr(a, b - a + 1);
}

// Expande los #include de un shader. depth evita bucles infinitos (a incluye b, b incluye a).
std::string expand(const std::string& relPath, int depth)
{
    if (depth > 8) fatal("demasiados #include anidados en " + relPath);

    const std::string text = requireText("shaders/" + relPath);
    std::istringstream in(text);
    std::ostringstream out;
    std::string line;
    int lineNo = 0;

    while (std::getline(in, line)) {
        ++lineNo;
        const std::string t = trim(line);
        if (t.rfind("#include", 0) == 0) {
            // Se espera:  #include "ruta/archivo.glsl"
            const size_t a = t.find('"'), b = t.rfind('"');
            if (a == std::string::npos || b == a)
                fatal(relPath + ":" + std::to_string(lineNo) + ": #include sin comillas");
            out << "// ---- include: " << t.substr(a + 1, b - a - 1) << " ----\n";
            out << expand(t.substr(a + 1, b - a - 1), depth + 1) << "\n";
        } else {
            out << line << "\n";
        }
    }
    return out.str();
}

}  // namespace

const std::string& root()
{
    // static: se busca una sola vez, la primera vez que alguien lo pide.
    static const std::string found = [] {
        const std::string cwd = GetWorkingDirectory();
        const std::string exe = GetApplicationDirectory();
        const std::string candidates[] = {
            COMPILED_DIR,
            exe + "resources/",
            cwd + "/resources/",
        };
        for (const std::string& c : candidates) {
            if (!c.empty() && DirectoryExists(c.c_str())) {
                TraceLog(LOG_INFO, "ASSETS: carpeta %s", c.c_str());
                return c;
            }
        }
        fatal("no encuentro la carpeta assets/. Ejecuta desde la carpeta del proyecto o recompila con CMake.");
    }();
    return found;
}

bool readText(const std::string& relPath, std::string& out)
{
    std::ifstream file(root() + "/" + relPath, std::ios::binary);
    if (!file) return false;
    std::ostringstream ss;
    ss << file.rdbuf();
    out = ss.str();
    return true;
}

std::string requireText(const std::string& relPath)
{
    std::string text;
    if (!readText(relPath, text)) fatal("falta el archivo " + root() + "/" + relPath);
    return text;
}

std::string shaderSource(const std::string& relPath)
{
    return expand(relPath, 0);
}

Shader loadShader(const std::string& name)
{
    const std::string vs = shaderSource(name + ".vs");
    const std::string fs = shaderSource(name + ".fs");
    Shader shader = LoadShaderFromMemory(vs.c_str(), fs.c_str());

    // Si falla la compilación, raylib devuelve el shader por defecto en su lugar.
    // Se guarda el código expandido para poder leer el error con sus líneas.
    if (shader.id == rlGetShaderIdDefault()) {
        const std::string base = std::string(GetApplicationDirectory()) + "failed_shader_" + name;
        SaveFileText((base + ".vs").c_str(), const_cast<char*>(vs.c_str()));
        SaveFileText((base + ".fs").c_str(), const_cast<char*>(fs.c_str()));
        fatal("el shader '" + name + "' no compila. Revisa el mensaje de arriba. "
              "Código expandido guardado en " + base + ".vs/.fs");
    }
    return shader;
}

}  // namespace assets

}  // namespace pw
}  // namespace su57
