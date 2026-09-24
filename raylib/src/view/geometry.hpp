#pragma once
// Infraestructura generica de mallas alambricas.
//
// Traduccion de notocar/pygame/src/view/geometry.py. Aqui NO vive ningun avion
// concreto: solo el contenedor de vertices y aristas y las primitivas de
// seccion. La malla de cada aparato vive junto a su fisica, en `vehicles`.
//
// Ejes cuerpo: x hacia el morro, y hacia el ala derecha, z hacia la panza.

#include <cmath>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/vecmath.hpp"
#include "view/theme.hpp"

namespace su57 {

struct Edge { int a, b; };

// Se llama WireMesh y no Mesh porque raylib ya define `Mesh` en el espacio
// global para sus mallas de triangulos. Ademas el nombre es mas preciso:
// esta es una malla ALAMBRICA, hecha de aristas y no de caras.
class WireMesh {
public:
    std::vector<Vec3> vertices;
    std::unordered_map<std::string, std::vector<Edge>> groups;

    // Anade una polilinea y devuelve los indices de sus vertices.
    std::vector<int> add(const std::string& group,
                         const std::vector<Vec3>& points,
                         bool closed = false, bool strip = true) {
        const int base = static_cast<int>(vertices.size());
        std::vector<int> idx;
        idx.reserve(points.size());
        for (const Vec3& p : points) {
            vertices.push_back(p);
            idx.push_back(static_cast<int>(vertices.size()) - 1);
        }
        if (strip) {
            auto& e = groups[group];
            for (std::size_t i = 0; i + 1 < idx.size(); ++i)
                e.push_back(Edge{idx[i], idx[i + 1]});
            if (closed && idx.size() > 2)
                e.push_back(Edge{idx.back(), idx.front()});
        }
        return idx;
    }

    void link(const std::string& group, int a, int b) {
        groups[group].push_back(Edge{a, b});
    }

    // Une dos secciones transversales (longitudinales del fuselaje)
    void link_rings(const std::string& group, const std::vector<int>& ra,
                    const std::vector<int>& rb) {
        const std::size_t n = std::min(ra.size(), rb.size());
        for (std::size_t i = 0; i < n; ++i) link(group, ra[i], rb[i]);
    }

    std::size_t edge_count() const {
        std::size_t n = 0;
        for (const auto& kv : groups) n += kv.second.size();
        return n;
    }
};

// Seccion transversal facetada del fuselaje.
//
// Superelipse con exponente < 1: achata los lados y marca las aristas, que
// es justo la geometria facetada de un avion furtivo. Con exponente 1 seria
// una elipse suave y pareceria un tubo.
inline std::vector<Vec3> ring(double x, double half_w, double z_top,
                              double z_bot, int n = 8) {
    std::vector<Vec3> pts;
    pts.reserve(n);
    for (int i = 0; i < n; ++i) {
        const double th = 2.0 * M_PI * i / n;
        const double c = std::cos(th), s = std::sin(th);
        const double y = half_w * std::copysign(std::pow(std::fabs(c), 0.72), c);
        // s > 0 recorre la mitad superior (z_top es negativa: arriba)
        const double z = (s > 0 ? z_top : z_bot) * std::pow(std::fabs(s), 0.85);
        pts.push_back(Vec3{x, y, z});
    }
    return pts;
}

// Color de cada grupo estructural. La malla y el panel usan exactamente los
// mismos colores para poder cruzar mundo 3D y leyenda de un vistazo.
inline Color part_color(const std::string& name) {
    using namespace theme;
    if (name == "fuselage") return PART_FUSELAGE;
    if (name == "wing") return PART_WING;
    if (name == "lerx") return PART_LERX;
    if (name == "vtail") return PART_VTAIL;
    if (name == "stab") return PART_STAB;
    if (name == "canopy") return PART_CANOPY;
    if (name == "nozzle") return PART_NOZZLE;
    if (name == "gear") return PART_GEAR;
    if (name == "intake") return PART_INTAKE;
    return PART_DETAIL;
}

}  // namespace su57
