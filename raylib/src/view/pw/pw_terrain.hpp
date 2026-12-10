#pragma once

// Terrain: dibuja el mundo con nivel de detalle (LOD) usando un quadtree.
//
// Quadtree:
//   - El nodo raíz cubre el mundo entero. Cada nodo se puede dividir en 4 hijos.
//   - Todos los nodos tienen la misma malla: CHUNK_RES x CHUNK_RES cuadrados.
//     Por eso un nodo grande tiene vértices más separados (menos detalle).
//   - Cada frame se recorre el árbol: un nodo se divide si la cámara está cerca.
//     Resultado: detalle fino cerca, nodos grandes y baratos lejos.
//
// Cuadrado de carga (distancia de dibujado):
//   - Solo se recorren los nodos que tocan un cuadrado de radio R centrado en la cámara.
//     Los de fuera no se generan, no se dibujan y se pueden borrar de memoria.
//   - Un nodo que cruza el borde del cuadrado se divide hasta tener R/4 de lado,
//     así el borde del cuadrado queda definido con esa precisión.
//   - La niebla termina antes del borde (ver view_settings.hpp), así el corte no se ve.
//
// Generación:
//   - Los nodos se generan cuando hacen falta, con un presupuesto de tiempo por frame.
//   - Mientras los hijos que hacen falta no estén listos, se sigue dibujando el padre. Así nunca hay huecos.
//   - Si cambia el detalle de props, los nodos afectados se rehacen poco a poco.
//     Mientras tanto se sigue dibujando la versión vieja.
//
// Faldones: entre nodos de distinto tamaño, los bordes no coinciden y quedarían grietas.
// Cada malla tiene un "faldón": una tira vertical que baja desde el borde y tapa la grieta.

#include "view/pw/pw_biome.hpp"
#include "view/pw/pw_config.hpp"
#include "view/pw/pw_props.hpp"
#include "view/pw/pw_view.hpp"
#include "view/pw/pw_world.hpp"

#include "raylib.h"

#include <array>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

namespace su57 {
namespace pw {

class World;
class PropLibrary;

class Terrain {
public:
    Terrain(const World& world, const PropLibrary& props);
    ~Terrain();

    Terrain(const Terrain&) = delete;
    Terrain& operator=(const Terrain&) = delete;

    // Aplica los ajustes de dibujado: radio del cuadrado de carga, niebla y detalle de props.
    // Es barato. Llamar cada vez que cambien los ajustes.
    void applySettings(const ViewSettings& settings);

    // Color de la bruma, en [0,1]. Lo manda el modelo de cielo del simulador
    // para que el horizonte del terreno y el del cielo sean el mismo color.
    void setFogColor(Vector3 color);
    Vector3 fogColor() const { return fogColor_; }

    // Color (y cantidad) de luz del momento. Multiplica el color ya horneado
    // por vertice: es lo que hace que el mundo se apague al anochecer sin
    // regenerar una sola malla.
    void setLightColor(Vector3 color);
    // Direccion y color del disco solar para reflejos del agua y dispersion atmosferica.
    void setSun(Vector3 dir, Vector3 color);
    // Intensidad de oclusion ambiental [0..1] (configurable en Ajustes).
    void setAmbientOcclusion(float strength);
    // Camara activa para recorte de frustum (omite ~65% de nodos fuera de vista).
    void setFrustum(const Camera3D& cam, float aspect);

    // Elige los nodos a dibujar y genera los que faltan, dentro del presupuesto de tiempo.
    void update(Vector3 camPos);

    // Genera todo lo necesario para la posición dada, sin límite de tiempo. Para el arranque.
    void preload(Vector3 camPos);

    // Dibuja el terreno y los props. Llamar dentro de BeginMode3D.
    void drawOpaque(Vector3 camPos, float time) const;

    // Dibuja el agua (mar, lagos y ríos). Llamar después de todo lo opaco.
    void drawWater(Vector3 camPos, float time) const;

    // Estadísticas para el modo debug y la UI.
    int nodesDrawn() const { return static_cast<int>(drawList_.size()); }
    int drawnTriangles() const;
    int drawnPropTriangles() const;
    int nodesCached() const { return static_cast<int>(nodes_.size()); }
    int nodesPending() const { return static_cast<int>(requests_.size() + stale_.size()); }

private:
    struct Node {
        Mesh terrain{};
        Mesh water{};
        Mesh props{};
        bool hasWater = false;
        bool hasProps = false;
        float minH = 0.0f;       // altura mínima y máxima, para decidir la división
        float maxH = 0.0f;
        float propsScale = 1.0f; // detalle de props con el que se generó
        long lastUsed = 0;       // último frame en que se recorrió

        // Props diferidos. Repartir cientos de árboles cuesta veinte veces
        // más que la malla del terreno (25 ms frente a 0,5), y hacerlo en el
        // mismo fotograma que la malla daba tirones de 25 ms. El nodo se
        // dibuja sin vegetación y los props se cosen en los fotogramas
        // siguientes, con presupuesto. Se guardan las muestras ya calculadas
        // para no volver a consultar el mundo.
        std::vector<TerrainSample> propSamples;
        std::vector<Surface> propSurfaces;
        float propSize = 0.0f;
        bool propsPending = false;

        // Reparto reanudable: el builder y el cursor viven aqui mientras el
        // nodo se completa entre fotogramas. Antes un nodo de césped costaba
        // hasta 25 ms en un solo frame.
        std::shared_ptr<MeshBuilder> propBuilder;
        ScatterState propScatter;
    };

    using NodeId = std::array<int, 3>;   // nivel, ix, iz

    static uint64_t key(int level, int ix, int iz);
    float nodeSize(int level) const;

    void step(Vector3 camPos, bool unlimited);
    void select(int level, int ix, int iz, Vector3 camPos);
    bool shouldSplit(int level, int ix, int iz, const Node& n, Vector3 camPos) const;
    Node generate(int level, int ix, int iz) const;
    void buildProps(uint64_t k, Node& n, bool unlimited) const;
    void unload(Node& n) const;
    void evict();

    const World& world_;
    const PropLibrary& props_;

    Material terrainMat_{};
    Material waterMat_{};
    int terrainViewLoc_ = -1;
    int waterViewLoc_ = -1;
    int waterTimeLoc_ = -1;
    int terrainLightLoc_ = -1;
    int waterLightLoc_ = -1;
    int terrainSunDirLoc_ = -1;
    int terrainSunColLoc_ = -1;
    int terrainAoLoc_ = -1;
    int waterSunDirLoc_ = -1;
    int waterSunColLoc_ = -1;
    Vector3 lightColor_{1.0f, 1.0f, 1.0f};

    // Frustum simplificado (cono/planos de camara) para descartar nodos fuera de vista
    bool hasFrustum_ = false;
    Vector3 fPos_{0, 0, 0}, fFwd_{1, 0, 0}, fRight_{0, 0, 1}, fUp_{0, 1, 0};
    float fTanY_ = 0.7f, fTanX_ = 1.2f;
    mutable int lastVisibleTris_ = 0;
    bool nodeVisible(uint64_t k, const Node& n) const;

    std::unordered_map<uint64_t, Node> nodes_;
    std::vector<uint64_t> drawList_;
    std::vector<NodeId> requests_;   // nodos nuevos que faltan
    std::vector<NodeId> stale_;      // nodos dibujados con props desactualizados
    long frame_ = 0;
    int maxLevel_ = 0;

    float viewDistance_ = cfg::VIEW_DISTANCE_DEFAULT;   // radio del cuadrado de carga
    float minNode_ = cfg::MIN_NODE_SIZE;                // nodo mas pequeno
    float propsScale_ = 1.0f;                           // detalle de props actual
    Vector3 fogColor_{cfg::SKY_R / 255.0f, cfg::SKY_G / 255.0f,
                      cfg::SKY_B / 255.0f};
};

}  // namespace pw
}  // namespace su57
