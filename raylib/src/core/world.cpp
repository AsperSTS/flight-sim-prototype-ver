#include "core/world.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace su57 {

Terrain::Terrain(unsigned seed) {
    WorldParams params;
    params.seed = seed;
    // Perezoso: la generación de un mundo de 4 millones de celdas se reparte
    // entre las pasadas de `prepare()` para que la pantalla de carga avance.
    // Cualquier consulta que llegue antes genera lo que falte de golpe.
    world_ = ProceduralWorld(params, true);

    // El portaaviones se fondea en el mar, 500 m al sur de la costa. El
    // ancla la elige el propio mundo: mar abierto rodeado de agua y tierra
    // cerca, para que al despegar se vea la costa y no una pared de montaña.
    // El fondeadero se fija en `finish()`, cuando el mundo ya está generado.
}

// --------------------------------------------------------------------------
// Tres pistas: una de costa, una de valle interior y una de meseta. Los
// emplazamientos salen del relieve generado, no de coordenadas escritas a
// mano, así que siguen siendo válidos con cualquier semilla.
std::vector<Terrain::StripSite> Terrain::strip_sites(int count) const {
    ensure_ready();
    const std::vector<LandSite> sites = world_.land_sites(9);

    struct Cand {
        StripSite site;
        double dist;
    };
    std::vector<Cand> candidates;
    candidates.reserve(sites.size());
    for (const LandSite& s : sites) {
        Cand c;
        c.site.north = static_cast<double>(s.x) - origin_n_;
        c.site.east = static_cast<double>(s.z) - origin_e_;
        c.site.elevation = static_cast<double>(s.height);
        c.site.heading = static_cast<double>(s.heading);
        c.site.temperature = s.temperature;
        c.site.moisture = s.moisture;
        c.dist = std::hypot(c.site.north, c.site.east);
        if (c.dist < 6000.0 || c.dist > 110000.0) continue;
        candidates.push_back(c);
    }
    std::sort(candidates.begin(), candidates.end(),
              [](const Cand& a, const Cand& b) { return a.dist < b.dist; });

    // Una pista por banda de altura. Si una banda no tiene candidato, se
    // rellena con el siguiente mejor, para que nunca falten pistas.
    std::vector<StripSite> out;
    const double bands[3][2] = {{8.0, 220.0}, {220.0, 900.0}, {900.0, 2600.0}};
    const int nb = 3;
    for (int b = 0; b < nb && static_cast<int>(out.size()) < count; ++b) {
        for (const Cand& c : candidates) {
            if (c.site.elevation < bands[b][0] || c.site.elevation >= bands[b][1])
                continue;
            bool far = true;
            for (const StripSite& o : out)
                if (std::hypot(o.north - c.site.north, o.east - c.site.east)
                    < 15000.0) { far = false; break; }
            if (!far) continue;
            out.push_back(c.site);
            break;
        }
    }
    if (static_cast<int>(out.size()) < count) {
        for (const Cand& c : candidates) {
            if (static_cast<int>(out.size()) >= count) break;
            bool far = true;
            for (const StripSite& o : out)
                if (std::hypot(o.north - c.site.north, o.east - c.site.east)
                    < 15000.0) { far = false; break; }
            if (!far) continue;
            out.push_back(c.site);
        }
    }
    return out;
}

}  // namespace su57
