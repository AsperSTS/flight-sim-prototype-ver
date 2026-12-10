#include "app/user_dir.hpp"
#include <algorithm>
#include "app/config.hpp"

#include <raylib.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace su57 {
namespace {

// Lector minimo: busca "clave" y devuelve el numero que sigue a los dos
// puntos. No valida el JSON entero porque no hace falta: el archivo lo
// escribe este mismo programa, y si alguien lo estropea a mano, el valor que
// no se encuentre conserva su predeterminado y el simulador arranca igual.
bool find_num(const std::string& src, const char* key, double& out) {
    const std::string k = std::string("\"") + key + "\"";
    const std::size_t p = src.find(k);
    if (p == std::string::npos) return false;
    const std::size_t c = src.find(':', p + k.size());
    if (c == std::string::npos) return false;
    out = std::atof(src.c_str() + c + 1);
    return true;
}

bool find_bool(const std::string& src, const char* key, bool& out) {
    const std::string k = std::string("\"") + key + "\"";
    const std::size_t p = src.find(k);
    if (p == std::string::npos) return false;
    const std::size_t c = src.find(':', p + k.size());
    if (c == std::string::npos) return false;
    const std::size_t t = src.find_first_not_of(" \t", c + 1);
    out = (t != std::string::npos && src.compare(t, 4, "true") == 0);
    return true;
}

void put_num(std::FILE* f, const char* key, double v, int dec, bool last) {
    std::fprintf(f, "  \"%s\": %.*f%s\n", key, dec, v, last ? "" : ",");
}
void put_int(std::FILE* f, const char* key, long v, bool last = false) {
    std::fprintf(f, "  \"%s\": %ld%s\n", key, v, last ? "" : ",");
}
void put_bool(std::FILE* f, const char* key, bool v, bool last = false) {
    std::fprintf(f, "  \"%s\": %s%s\n", key, v ? "true" : "false",
                 last ? "" : ",");
}

}  // namespace

// El archivo vive junto al ejecutable, no en el directorio de trabajo. Si se
// lanza desde un acceso directo de Windows con otro "Start in", los ajustes
// siguen encontrandose. GetApplicationDirectory no necesita ventana creada.
std::string Config::path() {
    return user_file("su57-ajustes.json", GetApplicationDirectory());
}

// --------------------------------------------------------------------------
void Config::apply_quality() {
    // Cada nivel mueve SOLO lo que cuesta rendimiento. Las preferencias del
    // usuario (unidades, hora, tolerancia a la G) nunca se tocan aqui: no
    // tienen coste y no son cuestion de hardware.
    switch (quality) {
    case 0:   // bajo
        terrain_rings = 4; terrain_cell = 56.0; msaa = 0;
        forest = false; haze = true; ambient_occlusion = false;
        ibl_reflections = false; flight_fx = false; aa = false;
        texture_bits = 16;
        break;
    case 1:   // medio
        terrain_rings = 5; terrain_cell = 36.0; msaa = 0;
        forest = true; haze = true; ambient_occlusion = true;
        ibl_reflections = true; flight_fx = true; aa = true;
        texture_bits = 32;
        break;
    case 2:   // alto
        terrain_rings = 6; terrain_cell = 24.0; msaa = 4;
        forest = true; haze = true; ambient_occlusion = true;
        ibl_reflections = true; flight_fx = true; aa = true;
        texture_bits = 32;
        break;
    default:  // ultra
        terrain_rings = 8; terrain_cell = 18.0; msaa = 4;
        forest = true; haze = true; ambient_occlusion = true;
        ibl_reflections = true; flight_fx = true; aa = true;
        texture_bits = 64;
        break;
    }
}

// --------------------------------------------------------------------------
bool Config::load(const std::string& file) {
    std::FILE* f = std::fopen(file.c_str(), "rb");
    if (!f) return false;
    std::string src;
    char buf[4096];
    std::size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) src.append(buf, n);
    std::fclose(f);

    double v = 0.0;
    if (find_num(src, "width", v)) width = static_cast<int>(v);
    if (find_num(src, "height", v)) height = static_cast<int>(v);
    if (find_num(src, "fps_limit", v)) fps_limit = static_cast<int>(v);
    find_bool(src, "vsync", vsync);
    if (find_num(src, "msaa", v)) msaa = static_cast<int>(v);
    find_bool(src, "fullscreen", fullscreen);

    if (find_num(src, "terrain_rings", v)) terrain_rings = static_cast<int>(v);
    if (find_num(src, "terrain_cell", v)) terrain_cell = v;
    find_bool(src, "texture", texture);
    find_bool(src, "shading", shading);
    find_bool(src, "haze", haze);
    find_bool(src, "forest", forest);
    find_bool(src, "clouds", clouds);
    if (find_num(src, "texture_bits", v)) texture_bits = static_cast<int>(v);
    if (find_num(src, "world_preset", v)) world_preset = static_cast<int>(v);
    if (find_num(src, "world_seed", v) && v >= 1.0) world_seed = static_cast<unsigned int>(v);

    if (find_num(src, "units", v)) units = static_cast<int>(v);
    if (find_num(src, "weather", v)) weather = static_cast<int>(v);
    if (find_num(src, "hour", v)) hour = v;
    if (find_num(src, "g_tolerance", v)) g_tolerance = v;
    find_bool(src, "arcade_mode", arcade_mode);
    if (find_num(src, "aircraft", v)) aircraft = static_cast<int>(v);
    if (find_num(src, "ai_difficulty", v)) ai_difficulty = static_cast<int>(v);

    find_bool(src, "hud_panel", hud_panel);
    if (find_num(src, "panel_alpha", v)) panel_alpha = v;
    if (find_num(src, "fov", v)) fov = std::clamp(v, 40.0, 110.0);
    if (find_num(src, "cockpit_shift", v)) cockpit_shift = std::clamp(v, -0.8, 0.8);
    if (find_num(src, "font_scale", v)) font_scale = static_cast<int>(v);
    find_bool(src, "show_radar", show_radar);
    find_bool(src, "show_forces", show_forces);
    find_bool(src, "show_trail", show_trail);

    if (find_num(src, "volume_master", v)) volume_master = v;
    if (find_num(src, "volume_engine", v)) volume_engine = v;
    if (find_num(src, "volume_voice", v)) volume_voice = v;
    find_bool(src, "muted", muted);
    if (find_num(src, "voice_language", v))
        voice_language = static_cast<int>(v);

    if (find_num(src, "quality", v)) quality = static_cast<int>(v);
    find_bool(src, "ambient_occlusion", ambient_occlusion);
    find_bool(src, "ibl_reflections", ibl_reflections);
    find_bool(src, "flight_fx", flight_fx);
    find_bool(src, "aa", aa);
    find_bool(src, "fov_effect", fov_effect);
    find_bool(src, "gamepad_enabled", gamepad_enabled);
    find_bool(src, "gamepad_invert_pitch", gamepad_invert_pitch);
    if (find_num(src, "gamepad_sensitivity", v)) gamepad_sensitivity = v;
    if (find_num(src, "gamepad_deadzone", v)) gamepad_deadzone = v;
    return true;
}

bool Config::save(const std::string& file) const {
    std::FILE* f = std::fopen(file.c_str(), "wb");
    if (!f) return false;
    std::fprintf(f, "{\n");
    std::fprintf(f, "  \"_\": \"su57-sim · ajustes. Se reescribe solo.\",\n");
    put_int(f, "width", width);
    put_int(f, "height", height);
    put_int(f, "fps_limit", fps_limit);
    put_bool(f, "vsync", vsync);
    put_int(f, "msaa", msaa);
    put_bool(f, "fullscreen", fullscreen);

    put_int(f, "terrain_rings", terrain_rings);
    put_num(f, "terrain_cell", terrain_cell, 1, false);
    put_bool(f, "texture", texture);
    put_bool(f, "shading", shading);
    put_bool(f, "haze", haze);
    put_bool(f, "forest", forest);
    put_bool(f, "clouds", clouds);
    put_int(f, "texture_bits", texture_bits);
    put_int(f, "world_preset", world_preset);
    put_int(f, "world_seed", static_cast<long>(world_seed));

    put_int(f, "units", units);
    put_int(f, "weather", weather);
    put_num(f, "hour", hour, 2, false);
    put_num(f, "g_tolerance", g_tolerance, 2, false);
    put_bool(f, "arcade_mode", arcade_mode);
    put_int(f, "aircraft", aircraft);
    put_int(f, "ai_difficulty", ai_difficulty);

    put_bool(f, "hud_panel", hud_panel);
    put_num(f, "panel_alpha", panel_alpha, 2, false);
    put_num(f, "fov", fov, 0, false);
    put_num(f, "cockpit_shift", cockpit_shift, 2, false);
    put_int(f, "font_scale", font_scale);
    put_bool(f, "show_radar", show_radar);
    put_bool(f, "show_forces", show_forces);
    put_bool(f, "show_trail", show_trail);

    put_num(f, "volume_master", volume_master, 2, false);
    put_num(f, "volume_engine", volume_engine, 2, false);
    put_num(f, "volume_voice", volume_voice, 2, false);
    put_bool(f, "muted", muted);
    put_int(f, "voice_language", voice_language);

    put_int(f, "quality", quality);
    put_bool(f, "ambient_occlusion", ambient_occlusion);
    put_bool(f, "ibl_reflections", ibl_reflections);
    put_bool(f, "flight_fx", flight_fx);
    put_bool(f, "aa", aa);
    put_bool(f, "fov_effect", fov_effect);
    put_bool(f, "gamepad_enabled", gamepad_enabled);
    put_bool(f, "gamepad_invert_pitch", gamepad_invert_pitch);
    put_num(f, "gamepad_sensitivity", gamepad_sensitivity, 2, false);
    put_num(f, "gamepad_deadzone", gamepad_deadzone, 2, true);
    std::fprintf(f, "}\n");
    std::fclose(f);
    return true;
}

}  // namespace su57
