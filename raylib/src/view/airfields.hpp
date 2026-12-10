#pragma once
// Bases aereas: pistas, balizas y torres de control.
//
// El escenario tenia un solo sitio donde aterrizar, el portaaviones, y de
// noche era invisible. Una pista sin luces no se encuentra: la razon de que
// los aerodromos reales gasten kilovatios en balizas es exactamente esa.
//
// Cada base es un dato, no codigo: se elige al arrancar entre los sitios
// llanos de tierra firme que encuentra el mundo procedural. La altura se
// consulta al terreno para que la pista quede apoyada en el suelo y no
// flotando ni enterrada.

#include <raylib.h>

#include <string>
#include <vector>

#include "core/vecmath.hpp"
#include "core/world.hpp"
#include "view/daynight.hpp"

namespace su57 {

struct Airfield {
    const char* name;
    double north, east;      // centro de la cabecera [m]
    double heading;          // rumbo de la pista [rad]
    double length, half_w;   // dimensiones [m]
    double elevation;        // cota del terreno, se rellena al construir
    bool tower;              // tiene torre con faro rotativo
    bool friendly = false;   // territorio aliado (capturado o base inicial)
};

class Airfields {
public:
    explicit Airfields(const Terrain& terrain) : terrain_(&terrain) {}
    ~Airfields();

    // Elige los emplazamientos consultando el terreno generado. Idempotente.
    // Es una tarea de carga: antes de que el mundo exista no hay donde buscar
    // pistas, y consultarlo dispararia toda la generacion.
    void build() const;
    // Libera pistas generadas tras regenerar el mundo con otra semilla.
    void reset();

    // Las luces se encienden de noche, como las de verdad: por debajo de
    // cierta luz ambiente, no antes.
    bool lights_forced = false;

    const std::vector<Airfield>& all() const { build(); return fields_; }
    std::vector<Airfield>& all_mut() { build(); return fields_; }
    int captured_count() const {
        build();
        int n = 0;
        for (const Airfield& f : fields_) if (f.friendly) ++n;
        return n;
    }
    // Captura la base hostil mas cercana dentro de `max_dist` metros.
    // Devuelve el indice capturado o -1 si ya era aliada o no hay ninguna.
    int capture_at(double n, double e, double max_dist = 900.0) {
        build();
        int best = -1;
        double best_d = max_dist;
        for (std::size_t i = 0; i < fields_.size(); ++i) {
            if (fields_[i].friendly) continue;
            const double d = std::hypot(fields_[i].north - n, fields_[i].east - e);
            if (d < best_d) { best_d = d; best = static_cast<int>(i); }
        }
        if (best >= 0) fields_[static_cast<std::size_t>(best)].friendly = true;
        return best;
    }

    // Cota del suelo si un punto cae sobre una pista; NaN si no. Lo usa el
    // tren de aterrizaje para que la pista sea SOLIDA, no pintada.
    bool surface_at(double n, double e, double& height_out) const;

    void draw(const Vec3& ac_pos, const TimeOfDay& tod, double view_dist,
              const Camera3D& cam);

private:
    // Una luz pendiente de dibujar. Se acumulan TODAS antes de pintar
    // ninguna: cada cambio de modo de mezcla obliga a rlgl a vaciar el lote
    // de triangulos acumulado, asi que envolver cada baliza en su propio
    // BeginBlendMode costaba un vaciado por luz y hundia los fotogramas de
    // 55 a 17. Agrupadas, son un solo bloque aditivo por cuadro.
    struct Light { Vec3 pos; double size, glow; Color col; };
    struct Beam { Vec3 top, dir; };

    // Geometria estatica de una pista. Se construye una vez por nivel de luz
    // y se dibuja con un solo DrawMesh. Antes se reconstruian unas 70 caras
    // por aerodromo en cada fotograma.
    struct FieldGfx {
        Mesh mesh{};
        double day = -1.0;
        bool ready = false;
    };

    mutable std::vector<Airfield> fields_;
    std::vector<Light> lights_;
    std::vector<Beam> beams_;
    std::vector<FieldGfx> gfx_;
    Material material_{};
    bool material_ready_ = false;
    Texture2D light_tex_{};
    bool light_tex_ready_ = false;
    const Terrain* terrain_ = nullptr;
    mutable bool built_ = false;

    void draw_one(const Airfield& f, const Vec3& ac_pos, const TimeOfDay& tod,
                  double dist, bool lights, FieldGfx& gfx);
    void flush_lights(const Camera3D& cam);
    void ensure_material();
    void ensure_light_tex();
};

}  // namespace su57
