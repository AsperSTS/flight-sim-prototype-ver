#pragma once
// Guardado y carga de partida (`su57-partida.json`).
// Guarda la posicion, velocidad, actitud, combustible, mandos, clima, hora y
// armamento exactos para continuar explorando el mundo desde el ultimo punto.

#include <string>

namespace su57 {

class Simulator;

struct SaveSummary {
    bool valid = false;
    double altitude_m = 0.0;
    double tas_kmh = 0.0;
    double mach = 0.0;
    double fuel_pct = 0.0;
    double hour = 10.0;
    double north_km = 0.0;
    double east_km = 0.0;
};

std::string default_save_path();
bool save_flight(const Simulator& sim, const std::string& path = {});
bool load_flight(Simulator& sim, const std::string& path = {});
SaveSummary peek_save(const std::string& path = {});

}  // namespace su57
