#pragma once
// Carpeta de datos del usuario: ajustes y partida guardada.
//
// Antes se escribia junto al ejecutable. Eso falla donde importa: dentro de
// un .app de macOS descargado (App Translocation lo monta de solo lectura y
// escribir ahi invalida la firma) y en Windows bajo "Program Files". Cada
// sistema tiene su sitio para esto:
//   macOS    ~/Library/Application Support/maz-simulator
//   Windows  %APPDATA%\maz-simulator
//   Linux    $XDG_DATA_HOME o ~/.local/share/maz-simulator

#include <cstdlib>
#include <filesystem>
#include <string>
#include <system_error>

namespace su57 {

inline std::string user_dir() {
    namespace fs = std::filesystem;
    fs::path base;
#if defined(_WIN32)
    if (const char* a = std::getenv("APPDATA")) base = a;
#elif defined(__APPLE__)
    if (const char* h = std::getenv("HOME")) base = fs::path(h) / "Library" / "Application Support";
#else
    if (const char* x = std::getenv("XDG_DATA_HOME")) base = x;
    else if (const char* h = std::getenv("HOME")) base = fs::path(h) / ".local" / "share";
#endif
    if (base.empty()) return {};                  // sin HOME: se usa el directorio actual
    base /= "maz-simulator";
    std::error_code ec;
    fs::create_directories(base, ec);
    if (ec) return {};
    return base.string() + std::string(1, static_cast<char>(fs::path::preferred_separator));
}

// Ruta completa de un archivo de usuario. Si el archivo aun no existe alli
// pero hay uno antiguo junto al ejecutable, se copia una sola vez: nadie
// pierde su partida ni sus ajustes al actualizar.
inline std::string user_file(const char* name, const char* legacy_dir) {
    namespace fs = std::filesystem;
    const std::string dir = user_dir();
    if (dir.empty()) return name;
    const std::string dst = dir + name;
    std::error_code ec;
    if (!fs::exists(dst, ec) && legacy_dir != nullptr && legacy_dir[0]) {
        const std::string old = std::string(legacy_dir) + name;
        if (fs::exists(old, ec)) fs::copy_file(old, dst, ec);
    }
    return dst;
}

}  // namespace su57
