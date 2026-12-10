#pragma once
// Sistema de interfaz: tipografia y primitivas de cristal.
//
// Una sola capa para que el menu, los ajustes, la carga y el HUD hablen el
// mismo idioma visual. Antes cada pantalla llamaba a DrawText con la fuente
// de consola de raylib y dibujaba sus propios marcos; el resultado eran
// cuatro estilos distintos conviviendo.
//
// Reglas del estilo, tomadas de las referencias:
//   1. Tipografia condensada, mayusculas y con tracking abierto. El ancho lo
//      da la letra, no el espaciado entre palabras.
//   2. Paneles de cristal: negro translucido, esquinas apenas redondeadas y
//      una hairline de un pixel. Nada de bordes gruesos ni degradados suaves.
//   3. La jerarquia se hace con tamano y opacidad, no con cajas invertidas.
//   4. El ambar es el acento de la interfaz; la menta es el color del HUD y
//      de los datos en vuelo. El rojo solo para lo que exige accion.

#include <raylib.h>

#include <string>
#include <vector>

#include "view/theme.hpp"

namespace su57 {
namespace ui {

// Peso de la tipografia. `Bold` cae sobre SemiBold: Barlow Condensed ya es
// estrecha y un cuarto peso no aporta nada que el tracking no resuelva.
enum class Weight { Regular, Medium, SemiBold, Bold = SemiBold };

// Carga las fuentes desde resources/fonts/. Se llama una vez, con el
// contexto de OpenGL ya creado. Si los archivos no estan, cae a la fuente
// por defecto de raylib y el programa sigue siendo usable.
void load();
void unload();
bool ready();

// --- Texto ----------------------------------------------------------------
// `tracking` son pixeles EXTRA entre letras (el espaciado del estilo). Todas
// las medidas y todos los dibujos pasan por aqui para que lo que se mide y
// lo que se pinta coincida siempre.
float width(const char* s, float size, float tracking = 0.0f,
            Weight w = Weight::Regular);
inline float width(const std::string& s, float size, float tracking = 0.0f,
                   Weight w = Weight::Regular) {
    return width(s.c_str(), size, tracking, w);
}
void text(float x, float y, const char* s, float size, Color c,
          float tracking = 0.0f, Weight w = Weight::Regular);
// Alineaciones. La vertical usa la altura de mayuscula, no la caja entera:
// centrar por la caja deja el texto opticamente alto.
void text_right(float right, float y, const char* s, float size, Color c,
                float tracking = 0.0f, Weight w = Weight::Regular);
void text_center(float cx, float y, const char* s, float size, Color c,
                 float tracking = 0.0f, Weight w = Weight::Regular);
void text_vmid(float x, float cy, const char* s, float size, Color c,
               float tracking = 0.0f, Weight w = Weight::Regular);
void text_right_vmid(float right, float cy, const char* s, float size, Color c,
                     float tracking = 0.0f, Weight w = Weight::Regular);

// Sombra de texto: el HUD se dibuja sobre cielo y terreno, y una menta fina
// sobre un cielo claro desaparece. La sombra de un pixel devuelve el
// contraste sin encerrar cada dato en una caja.
void set_text_shadow(bool on);
// Resplandor leve del color del texto (HUD estilo Ace Combat).
void set_text_glow(bool on);

// Parte un texto en lineas que quepan en `max_w`. Respeta los '\n' literales.
std::vector<std::string> wrap(const char* s, float size, float max_w,
                              float tracking = 0.0f,
                              Weight w = Weight::Regular);

// --- Primitivas de panel --------------------------------------------------
// Relleno de cristal: negro translucido + borde de un pixel. `alpha` es la
// opacidad del relleno, [0,1].
void glass(Rectangle r, float alpha = 0.74f, float radius = 5.0f);
void outline(Rectangle r, Color c, float radius = 5.0f, float thickness = 1.0f);
// Esquinas en L, como las de una pantalla de datos. No cierran el marco: se
// leen como marcas de recorte, no como una caja mas.
void brackets(Rectangle r, float len, Color c, float thickness = 1.0f);
// Hairline horizontal o vertical de un pixel.
void hline(float x0, float x1, float y, Color c);
void vline(float x, float y0, float y1, Color c);

// Fila de menu seleccionada o bajo el raton: relleno en degradado que nace en
// la barra de acento y se apaga hacia la derecha, barra con halo y filo
// inferior. Una sola definicion para menu, pausa, ajustes y servidores.
void row_highlight(Rectangle r, bool active, bool hover,
                   Color accent = Color{233, 180, 90, 255});

// Barra fina con carril. Es la sustitucion del vumetro de diodos: misma
// lectura de un golpe, sin fingir una resolucion que el dato no tiene.
void bar(Rectangle r, double frac, Color fill, Color track);
// Barra centrada en cero, para mandos y derrape.
void bar_center(Rectangle r, double frac, Color fill, Color track);

// Etiqueta pequena de seccion: texto en mayusculas con tracking y una
// hairline que la prolonga hasta el borde derecho del panel.
void label_rule(float x, float y, float right, const char* s, Color c,
                Color rule_c);

// --- Controles y simbolos ---------------------------------------------------
// Iconos de teclas y mandos (Kenney Input Prompts, CC0), cargados de
// resources/prompts/. `label` es la leyenda del juego ("A", "RT", "ESC",
// "5"...). Si no hay icono para esa leyenda se cae al dibujo vectorial de
// keycap/pad_button, asi que una leyenda nueva nunca deja un hueco.
// Devuelve el ancho dibujado, o 0 si no habia icono y no se dibujo nada.
float prompt(float x, float y, const char* label, bool pad, float h,
             Color tint = Color{233, 242, 244, 255});
// Ancho que ocuparia keycap/pad_button con esa leyenda, para centrar filas
// antes de dibujarlas.
float prompt_width(const char* label, bool pad, float size);

// Barra de ayudas: filas de "[icono] [icono] ACCION" para los pies de
// pantalla. Reemplaza las cadenas tipo "FLECHAS / W S  MOVER", que no se
// distinguian del resto del texto y obligaban a leer para saber que tecla.
// Cada ayuda puede llevar varias teclas (p. ej. LB y RB para una accion).
// Leyendas extra con icono: UP DOWN LEFT RIGHT en teclado; DPAD y DPADH en mando.
struct Hint {
    std::vector<const char*> keys;
    const char* action;
};
float hint_bar_width(const std::vector<Hint>& hints, bool pad, float size = 10.0f);
void hint_bar(float x, float y, const std::vector<Hint>& hints, bool pad,
              Color action_c = Color{147, 163, 178, 255}, float size = 10.0f);
void hint_bar_center(float cx, float y, const std::vector<Hint>& hints, bool pad,
                     Color action_c = Color{147, 163, 178, 255}, float size = 10.0f);
void hint_bar_right(float right, float y, const std::vector<Hint>& hints, bool pad,
                    Color action_c = Color{147, 163, 178, 255}, float size = 10.0f);

// Una tecla dibujada como tecla: cuerpo, borde inferior mas claro (da relieve)
// y la legenda centrada. Devuelve el ancho para encadenar.
float keycap(float x, float y, const char* label, float size = 10.0f,
             Color tint = Color{233, 242, 244, 255});
// Boton de mando: circulo con la letra en el color de la consola (A verde,
// B rojo, X azul, Y amarillo). Los gatillos y el stick llevan pildora.
// Devuelve el ancho.
float pad_button(float x, float y, const char* label, float size = 10.0f);
// Pareja "control + accion": [TECLA] ACCION. `pad` elige el dibujo.
float hint(float x, float y, const char* key, const char* action, bool pad,
           Color action_c = Color{147, 163, 178, 255});
// Iconos vectoriales de 14 px aprox., para no escribir "MISILES" en cada fila.
enum class Icon { Missile, Flare, Bullet, Hull, Fuel, Target, Wing, Skull, Check };
void icon(Icon i, float cx, float cy, float size, Color c);
// Fila de pastillas llenas/vacias. Cada una es una unidad de municion.
void pips(float x, float y, int have, int max, float pip_w, float pip_h,
          Color on, Color off, float gap = 3.0f);

}  // namespace ui
}  // namespace su57
