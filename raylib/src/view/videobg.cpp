#include "view/videobg.hpp"

// El raylib del proyecto se compila SIN decodificador JPEG, asi que
// LoadImage("f001.jpg") falla con "Data format not supported". Se usa el
// stb_image.h que raylib ya lleva vendorizado, restringido a JPEG y con
// enlace estatico para no chocar con la copia interna de raylib. No se anade
// ninguna dependencia ni se toca el build.
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#include "external/stb_image.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace su57 {
namespace {

// Mismas rutas que las fuentes y los iconos: con RESOURCES_PATH en una
// compilacion normal, y relativas cuando se lanza desde otra carpeta.
const char* const ROOTS[] = {
#ifdef RESOURCES_PATH
    RESOURCES_PATH,
#endif
    "raylib/resources/",
    "resources/",
    "../resources/",
    "../../resources/",
};

std::string frame_path(const std::string& dir, int i) {
    char b[32];
    std::snprintf(b, sizeof(b), "f%03d.jpg", i + 1);
    return dir + b;
}

}  // namespace

namespace {
// Decodifica un fotograma a RGB de 8 bits. El buffer lo libera el llamador
// con stbi_image_free. Devuelve nullptr si falta el archivo o no es JPEG.
unsigned char* decode(const std::string& path, int& w, int& h) {
    int n = 0;
    unsigned char* bytes = LoadFileData(path.c_str(), &n);
    if (!bytes) return nullptr;
    int ch = 0;
    unsigned char* px = stbi_load_from_memory(bytes, n, &w, &h, &ch, 3);
    UnloadFileData(bytes);
    return px;
}
}  // namespace

Texture2D load_jpeg_texture(const char* rel_path) {
    for (const char* root : ROOTS) {
        const std::string path = std::string(root) + rel_path;
        if (!FileExists(path.c_str())) continue;
        int w = 0, h = 0;
        unsigned char* px = decode(path, w, h);
        if (!px) continue;
        Image img{px, w, h, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8};
        Texture2D t = LoadTextureFromImage(img);
        stbi_image_free(px);
        if (t.id == 0) continue;
        // 1920 -> 1280 es una reduccion de 1.5x: con mipmaps no hay escalones.
        GenTextureMipmaps(&t);
        SetTextureFilter(t, TEXTURE_FILTER_TRILINEAR);
        return t;
    }
    return Texture2D{};
}

void draw_cover(const Texture2D& tex, int w, int h, unsigned char alpha) {
    if (tex.id == 0) return;
    const float tw = static_cast<float>(tex.width), th = static_cast<float>(tex.height);
    const float k = std::max(static_cast<float>(w) / tw, static_cast<float>(h) / th);
    const float sw = static_cast<float>(w) / k, sh = static_cast<float>(h) / k;
    DrawTexturePro(tex, Rectangle{(tw - sw) * 0.5f, (th - sh) * 0.5f, sw, sh},
                   Rectangle{0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h)},
                   Vector2{0.0f, 0.0f}, 0.0f, Color{255, 255, 255, alpha});
}

bool VideoBg::open(const char* sub) {
    if (count_ > 0) return true;
    for (const char* root : ROOTS) {
        const std::string d = std::string(root) + "menu-video/" + sub + "/";
        if (!FileExists(frame_path(d, 0).c_str())) continue;
        dir_ = d;
        break;
    }
    if (dir_.empty()) return false;
    int n = 0;
    while (FileExists(frame_path(dir_, n).c_str())) ++n;
    if (n == 0) return false;

    int w = 0, h = 0;
    unsigned char* px = decode(frame_path(dir_, 0), w, h);
    if (!px) return false;
    // La textura nace del primer fotograma: UpdateTexture exige que los
    // datos nuevos tengan su mismo tamano y formato.
    Image img{px, w, h, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8};
    tex_ = LoadTextureFromImage(img);
    stbi_image_free(px);
    if (tex_.id == 0) return false;
    SetTextureFilter(tex_, TEXTURE_FILTER_BILINEAR);
    count_ = n;
    cur_ = 0;
    t0_ = GetTime();
    return true;
}

void VideoBg::close() {
    if (tex_.id != 0) UnloadTexture(tex_);
    tex_ = Texture2D{};
    count_ = 0;
    cur_ = -1;
}

void VideoBg::load_frame(int i) {
    int w = 0, h = 0;
    unsigned char* px = decode(frame_path(dir_, i), w, h);
    if (!px) return;
    if (w == tex_.width && h == tex_.height) UpdateTexture(tex_, px);
    stbi_image_free(px);
}

void VideoBg::update(double now) {
    if (count_ <= 0) return;
    // El reloj de pared y no un contador por cuadro: si el menu tarda en
    // dibujarse, el video salta fotogramas en vez de ir en camara lenta.
    const long long n = static_cast<long long>(std::floor((now - t0_) * FPS));
    const int idx = static_cast<int>(((n % count_) + count_) % count_);
    if (idx == cur_) return;
    cur_ = idx;
    load_frame(idx);
}

void VideoBg::draw(int w, int h, unsigned char alpha) const {
    if (count_ <= 0) return;
    draw_cover(tex_, w, h, alpha);
}

}  // namespace su57
