#pragma once
// Fondo de video en bucle para el menu principal.
//
// raylib no reproduce video y anadir libav seria una dependencia nueva para
// cinco segundos de fondo. El clip se convirtio a una secuencia de JPEG
// (resources/menu-video/f001.jpg ...) y aqui se muestra un fotograma por
// vez en UNA sola textura: la memoria de video es la de un fotograma, no la
// del clip entero (119 fotogramas a 1280x720 serian ~440 MB).
#include <raylib.h>

#include <string>

namespace su57 {

// Imagen JPEG suelta de resources/ (p. ej. "ui/loading-bg.jpg"), por el mismo
// motivo que el video: este raylib no trae decodificador JPEG. Devuelve una
// textura con id 0 si no se encuentra.
Texture2D load_jpeg_texture(const char* rel_path);

// Dibuja una textura a pantalla completa recortando para cubrir, sin deformar.
void draw_cover(const Texture2D& tex, int w, int h, unsigned char alpha = 255);

class VideoBg {
public:
    // Busca resources/menu-video/<sub>/ y deja listo el primer fotograma.
    // Devuelve false si no esta; el llamador cae entonces al fondo de
    // gradiente de siempre.
    bool open(const char* sub);
    void close();
    bool ready() const { return count_ > 0; }

    // Avanza el reloj interno a `now` (segundos) y decodifica solo si cambio
    // el fotograma: el clip va a 24 Hz y la ventana a 60, asi que 2 de cada
    // 3 cuadros no cuestan nada.
    void update(double now);

    // Dibuja a pantalla completa recortando para cubrir (como `cover` en
    // CSS), sin deformar. `alpha` permite fundir entre dos videos; el
    // oscurecido para que el texto gane lo pone quien compone la pantalla,
    // una sola vez, y no cada video.
    void draw(int w, int h, unsigned char alpha = 255) const;

private:
    void load_frame(int i);

    Texture2D tex_{};
    int count_ = 0;
    int cur_ = -1;
    double t0_ = 0.0;
    std::string dir_;
    static constexpr double FPS = 24.0;
};

}  // namespace su57
