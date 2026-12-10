#include "view/paths.hpp"

#include <raylib.h>

namespace su57 {

std::vector<std::string> resource_roots() {
    std::vector<std::string> raices;
#ifdef RESOURCES_PATH
    raices.emplace_back(RESOURCES_PATH);
#endif
    // Un paquete .app de macOS pone el binario en Contents/MacOS/, y desde
    // ahi `resources/` esta al lado o en Contents/Resources/. Con esto el
    // programa funciona aunque se lance con doble clic desde Finder.
    const char* dir = GetApplicationDirectory();
    if (dir != nullptr && dir[0] != '\0') {
        const std::string base(dir);
        raices.emplace_back(base + "resources/");
        raices.emplace_back(base + "../Resources/resources/");
    }
    raices.emplace_back("raylib/resources/");
    raices.emplace_back("resources/");
    raices.emplace_back("../resources/");
    raices.emplace_back("../../resources/");
    return raices;
}

std::string resource_path(const std::string& rel) {
    for (const std::string& raiz : resource_roots()) {
        const std::string ruta = raiz + rel;
        if (FileExists(ruta.c_str())) return ruta;
    }
    return {};
}

}  // namespace su57
