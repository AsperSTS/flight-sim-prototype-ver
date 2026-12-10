#pragma once
// Mundo procedural: un continente rodeado de mar, con ríos y lagos.
//
// Portado del proyecto `proceduralworldrust` (minimal3d) para que el
// simulador vuele sobre un mundo GENERADO y no sobre una geografía dibujada
// a mano. La generación tiene cuatro pasos y cada uno depende del anterior:
//
//   1. ALTURAS. Cinco capas de ruido: continentalidad (tierra o mar),
//      fondo marino o llanura, colinas, cordilleras (ruido ridged) y relieve
//      fino. El borde del mundo siempre es mar.
//   2. RELLENO DE DEPRESIONES (priority flood). Cada hoyo sube hasta su
//      borde más bajo. El agua que queda dentro es un lago.
//   3. DRENAJE. Después del relleno toda celda tiene un vecino más bajo, así
//      que siguiéndolo siempre el agua llega al mar. Se acumula la lluvia de
//      arriba abajo: donde se junta mucha, hay un río. Los afluentes se suman
//      solos porque dos ríos que bajan a la misma celda comparten caudal.
//   4. CLIMA. Temperatura y humedad de ruido de muy baja frecuencia, con la
//      temperatura corregida por la altura. De ahí salen desierto, selva,
//      estepa, bosque, tundra y nieve.
//
// Hay dos niveles de detalle:
//   - Una rejilla gruesa (COARSE_RES x COARSE_RES) con el drenaje, los lagos
//     y la costa. Se calcula UNA vez y ocupa unos pocos MB.
//   - `sample(x, z)`: altura fina en cualquier punto, con el cauce excavado
//     y el clima. Es lo que consultan la malla del terreno, el avión,
//     los aeródromos y el bosque.
//
// Nada de este archivo sabe que existe una ventana: usa solo <cmath> y STL,
// igual que el resto del núcleo, para que las pruebas puedan enlazarlo.

#include <cstdint>
#include <vector>

namespace su57 {

// Valor que significa "aquí no hay agua".
inline constexpr float NO_WATER = -1.0e9f;

// Parámetros del mundo. Las distancias van en metros.
//
// Los valores no son los del minimal3d original: aquel mundo medía 16 km y
// se recorre a pie. Un caza a 250 m/s cruza 16 km en un minuto, y a 900 km/h
// un continente de 64 km se termina en cuatro minutos, así que el escenario
// se escala a 256 km (16 veces el área) manteniendo la misma resolución de
// celda: 125 m, que es lo que necesita un río para seguir leyéndose como río.
struct WorldParams {
    float size = 256000.0f;         // lado del mundo (continente + mar)
    int res = 2048;                 // celdas de la rejilla gruesa
    float sea_level = 0.0f;
    float ocean_depth = 400.0f;
    float lowland = 90.0f;          // altura de las tierras bajas
    float hills = 240.0f;           // amplitud de las colinas
    float mountain = 5400.0f;       // altura maxima de las cordilleras (escala Iztaccihuatl / Alpes)
    float mountain_wavelength = 10500.0f;
    float detail = 1.5f;            // relieve fino del suelo
    uint32_t seed = 1337u;
    int preset = 0;                 // 0 cordillera, 1 himalaya, 2 canon rojo, 3 archipielago

    // El caudal se mide en celdas de lluvia acumulada, y cada celda ahora
    // drena cuatro veces más terreno que en el mundo de 64 km. El umbral baja
    // en la misma proporción para que sigan apareciendo los mismos ríos.
    float river_min_flow = 15.0f;   // caudal mínimo para ser río
    float river_min_width = 14.0f;
    float river_max_width = 180.0f;
    float river_min_depth = 2.0f;
    float river_max_depth = 16.0f;
    float river_bank_slope = 0.35f;
    float river_valley_width = 160.0f;
    float lake_min_depth = 2.0f;
};

inline WorldParams world_params_for_preset(uint32_t seed, int preset) {
    WorldParams p;
    p.seed = seed;
    p.preset = (preset < 0 || preset > 3) ? 0 : preset;
    switch (p.preset) {
    case 1:  // HIMALAYA: cordilleras extremas de 7600 m, valles profundos y glaciares
        p.mountain = 7600.0f;
        p.mountain_wavelength = 11500.0f;
        p.hills = 300.0f;
        p.lowland = 140.0f;
        break;
    case 2:  // CANON ROJO: mesetas aridas, desiertos y canones tipo Colorado
        p.mountain = 4400.0f;
        p.mountain_wavelength = 10500.0f;
        p.hills = 260.0f;
        p.lowland = 190.0f;
        break;
    case 3:  // ARCHIPIELAGO: islas volcanicas, bahias y estrechos
        p.mountain = 4800.0f;
        p.mountain_wavelength = 8800.0f;
        p.hills = 240.0f;
        p.lowland = 75.0f;
        break;
    default: // CORDILLERA: volcanes nevados (~5400 m), bosques, canones y costas
        p.mountain = 5400.0f;
        p.mountain_wavelength = 10500.0f;
        p.hills = 250.0f;
        p.lowland = 110.0f;
        break;
    }
    return p;
}

inline const char* world_preset_name(int preset) {
    static const char* const N[4] = {"CORDILLERA", "HIMALAYA 8000M", "CANON ROJO", "ARCHIPIELAGO"};
    return N[(preset < 0 || preset > 3) ? 0 : preset];
}

// Un punto del mundo tal y como se consulta desde el juego.
struct WorldSample {
    float height = 0.0f;            // suelo, con el cauce del río excavado
    float water = NO_WATER;         // nivel del agua, o NO_WATER
    float riverBank = 0.0f;         // 1 dentro del cauce, 0 lejos de la orilla
    float temperature = 0.5f;       // 0 frío, 1 calor (ya corregida por altura)
    float moisture = 0.5f;          // 0 seco, 1 húmedo
    bool sea = false;
    bool lake = false;

    bool underwater() const { return water != NO_WATER && water > height; }
};

// Suelo y clima en un punto, ya resueltos a pesos de material y a un color.
struct SurfaceWeights {
    float sand = 0.0f;
    float rock = 0.0f;
    float snow = 0.0f;
    float r = 0.0f, g = 0.0f, b = 0.0f;   // albedo del suelo, 0..255
    float treeDensity = 0.0f;             // 0..1: probabilidad de árbol
};

// Un sitio de tierra firme y llano, candidato a pista de aterrizaje.
struct LandSite {
    float x = 0.0f, z = 0.0f;       // coordenadas del mundo
    float height = 0.0f;
    float slope = 0.0f;             // pendiente media local
    float heading = 0.0f;           // dirección de mínima pendiente [rad]
    float temperature = 0.5f;
    float moisture = 0.5f;
};

class ProceduralWorld {
public:
    // `lazy` deja el mundo sin generar: entonces hay que llamar a
    // `generate_stage()` hasta que devuelva true. Sirve para repartir el
    // coste entre fotogramas y que la pantalla de carga avance de verdad.
    explicit ProceduralWorld(const WorldParams& params = WorldParams{},
                             bool lazy = false);

    // Genera de golpe lo que falte. Idempotente.
    void generate();
    // Una etapa por llamada. Devuelve true cuando el mundo queda listo.
    bool generate_stage();
    bool ready() const { return ready_; }
    // Alturas, lagos, drenaje y luz. La luz se hornea una vez: las sombras de
    // montaña que modelan el relieve cuestan demasiado por fotograma.
    static constexpr int STAGES = 4;

    const WorldParams& params() const { return p_; }
    float half_extent() const { return half_; }
    int resolution() const { return res_; }
    float cell_size() const { return cell_; }
    float node_coord(int i) const { return static_cast<float>(i) * cell_ - half_; }

    // Altura del suelo, sin consultar el clima (camino rápido).
    float height(float x, float z) const;

    // Suelo + agua, sin clima. Es lo que necesita la física en cada paso.
    WorldSample ground(float x, float z) const;

    // Suelo + agua + clima. Es lo que necesitan el color y la vegetación.
    WorldSample sample(float x, float z) const;

    // Materiales y color del suelo para una muestra y una normal (ny = 1
    // plano, menor = más pendiente).
    SurfaceWeights surface(const WorldSample& s, float ny) const;

    // Sombra de montaña (1 = sol, 0 = tapado) y oclusión ambiental
    // (1 = abierto, menos de 1 = valle). Se hornean en una rejilla gruesa y
    // se interpolan: es lo que da volumen al relieve sin coste por fotograma.
    float shadow_at(float x, float z) const;
    float ao_at(float x, float z) const;

    // Punto de mar abierto junto a la costa, apto para el portaaviones.
    // Es determinista: mismo mundo, mismo fondeadero.
    void coast_anchor(float& x, float& z) const;

    // Candidatos de pista: tierra firme, sin agua, con poca pendiente.
    // `stride` es el paso de la búsqueda en celdas gruesas (más grande =
    // menos candidatos y menos tiempo).
    std::vector<LandSite> land_sites(int stride = 10) const;

    int river_cells() const { return river_count_; }
    int lake_cells() const { return lake_count_; }
    float max_height() const { return max_height_; }

private:
    int index(int i, int j) const { return j * res_ + i; }
    bool in_grid(int i, int j) const {
        return i >= 0 && j >= 0 && i < res_ && j < res_;
    }

    // Altura solo con ruido, sin ríos.
    float base_height(float x, float z) const;
    // Temperatura y humedad, con el frío de la altura aplicado.
    void climate(float x, float z, float h, float& t, float& m) const;

    void build_heights();
    void fill_depressions();
    void build_drainage();
    void build_lighting();

    // Excava los ríos cercanos y devuelve el nivel de agua de río o lago.
    void apply_water(float x, float z, float base, WorldSample& s) const;

    float bilinear(const std::vector<float>& field, float x, float z) const;

    WorldParams p_;
    int res_;
    float cell_;
    float half_;
    float max_height_ = 0.0f;

    std::vector<float> base_;       // altura del ruido
    std::vector<float> filled_;     // altura tras rellenar depresiones
    std::vector<int> down_;         // nodo aguas abajo, -1 en mar o borde
    std::vector<float> flow_;       // caudal acumulado
    std::vector<uint8_t> river_;    // 1 si el nodo es río
    std::vector<uint8_t> lake_;     // 1 si el nodo es lago
    std::vector<float> node_x_;     // posición del nodo, con algo de azar
    std::vector<float> node_z_;
    std::vector<float> width_;      // ancho del cauce
    std::vector<float> depth_;      // profundidad del cauce
    std::vector<float> surface_;    // nivel del agua del río

    // Luz horneada en una rejilla gruesa (res/stride).
    int light_res_ = 0;
    float light_cell_ = 0.0f;
    std::vector<float> shadow_;
    std::vector<float> ao_;
    float light_bilinear(const std::vector<float>& f, float x, float z) const;

    int river_count_ = 0;
    int lake_count_ = 0;
    int stage_ = 0;
    bool ready_ = false;

    float anchor_x_ = 0.0f, anchor_z_ = 0.0f;
};

}  // namespace su57
