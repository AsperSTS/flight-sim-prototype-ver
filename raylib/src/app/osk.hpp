#pragma once
// Teclado en pantalla para escribir con mando (y con raton).
//
// Un campo de texto que solo acepta el teclado fisico deja fuera a quien juega
// con mando, y en el multijugador hay que escribir el nombre y la IP. Este
// teclado se abre sobre cualquier pantalla: cruceta o stick para moverse, A
// para pulsar una tecla, X para borrar, Y o START para aceptar, B para
// cancelar. El teclado fisico y el raton tambien funcionan mientras esta
// abierto, asi que sirve igual para todos.

#include <raylib.h>

#include <string>
#include <vector>

namespace su57 {

class Osk {
public:
    enum class Kind { NAME, IP, PORT };

    void open(const char* title, const std::string& initial, Kind kind);
    bool active() const { return active_; }
    // Se pone a true UN fotograma cuando se cierra; `accepted` dice si el
    // texto debe guardarse.
    bool finished = false;
    bool accepted = false;
    const std::string& text() const { return text_; }

    // Escribe un caracter como si viniera del teclado fisico. Lo usa la
    // pantalla que abre el teclado al detectar que se empezo a teclear.
    void type_char(int ch);
    void update(double dt);
    void draw(int w, int h) const;

private:
    struct Key { std::string label; int action; };   // action: 0 letra, 1 borrar, 2 listo, 3 cancelar, 4 limpiar
    bool active_ = false;
    Kind kind_ = Kind::NAME;
    std::string title_;
    std::string text_;
    std::vector<std::vector<Key>> rows_;
    int row_ = 0, col_ = 0;
    double t_ = 0.0;

    std::size_t max_len() const;
    bool allowed(int ch) const;
    void build();
    void press(const Key& k);
    Rectangle key_rect(int r, int c, int w, int h) const;
    Rectangle panel_rect(int w, int h) const;
    void clamp_cursor();
};

}  // namespace su57
