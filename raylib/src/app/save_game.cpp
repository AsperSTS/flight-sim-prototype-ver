#include "app/save_game.hpp"

#include <raylib.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "app/sim_loop.hpp"

namespace su57 {
namespace {

bool find_num(const std::string& src, const char* key, double& out) {
    const std::string k = std::string("\"") + key + "\"";
    const std::size_t p = src.find(k);
    if (p == std::string::npos) return false;
    const std::size_t c = src.find(':', p + k.size());
    if (c == std::string::npos) return false;
    out = std::atof(src.c_str() + c + 1);
    return true;
}

bool find_bool(const std::string& src, const char* key, bool& out) {
    const std::string k = std::string("\"") + key + "\"";
    const std::size_t p = src.find(k);
    if (p == std::string::npos) return false;
    const std::size_t c = src.find(':', p + k.size());
    if (c == std::string::npos) return false;
    const std::size_t t = src.find_first_not_of(" \t", c + 1);
    out = (t != std::string::npos && src.compare(t, 4, "true") == 0);
    return true;
}

std::string read_all(const std::string& path) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return {};
    std::fseek(f, 0, SEEK_END);
    const long sz = std::ftell(f);
    if (sz <= 0 || sz > 1 << 20) { std::fclose(f); return {}; }
    std::rewind(f);
    std::string out(static_cast<std::size_t>(sz), '\0');
    const std::size_t got = std::fread(&out[0], 1, out.size(), f);
    std::fclose(f);
    out.resize(got);
    return out;
}

}  // namespace

std::string default_save_path() {
    const char* dir = GetApplicationDirectory();
    if (dir && dir[0]) return std::string(dir) + "su57-partida.json";
    return "su57-partida.json";
}

bool save_flight(const Simulator& sim, const std::string& path) {
    if (sim.dyn.crashed) return false;
    const std::string p = path.empty() ? default_save_path() : path;
    std::FILE* f = std::fopen(p.c_str(), "wb");
    if (!f) return false;

    const FlightDynamics& d = sim.dyn;
    const Controls& c = sim.controls;
    std::fprintf(f, "{\n");
    std::fprintf(f, "  \"version\": 1,\n");
    std::fprintf(f, "  \"t\": %.3f,\n", d.t);
    std::fprintf(f, "  \"pos_n\": %.4f,\n", d.pos.x);
    std::fprintf(f, "  \"pos_e\": %.4f,\n", d.pos.y);
    std::fprintf(f, "  \"pos_d\": %.4f,\n", d.pos.z);
    std::fprintf(f, "  \"vel_u\": %.4f,\n", d.vel.x);
    std::fprintf(f, "  \"vel_v\": %.4f,\n", d.vel.y);
    std::fprintf(f, "  \"vel_w\": %.4f,\n", d.vel.z);
    std::fprintf(f, "  \"qw\": %.8f,\n", d.quat.w);
    std::fprintf(f, "  \"qx\": %.8f,\n", d.quat.x);
    std::fprintf(f, "  \"qy\": %.8f,\n", d.quat.y);
    std::fprintf(f, "  \"qz\": %.8f,\n", d.quat.z);
    std::fprintf(f, "  \"p\": %.6f,\n", d.omega.x);
    std::fprintf(f, "  \"q\": %.6f,\n", d.omega.y);
    std::fprintf(f, "  \"r\": %.6f,\n", d.omega.z);
    std::fprintf(f, "  \"fuel\": %.2f,\n", d.fuel);
    std::fprintf(f, "  \"spool\": %.4f,\n", d.prop.spool);
    std::fprintf(f, "  \"ab_spool\": %.4f,\n", d.prop.ab_spool);
    std::fprintf(f, "  \"throttle\": %.4f,\n", c.throttle);
    std::fprintf(f, "  \"afterburner\": %s,\n", c.afterburner ? "true" : "false");
    std::fprintf(f, "  \"gear\": %.3f,\n", c.gear);
    std::fprintf(f, "  \"flaps\": %.3f,\n", c.flaps);
    std::fprintf(f, "  \"speedbrake\": %.3f,\n", c.speedbrake);
    std::fprintf(f, "  \"parking_brake\": %s,\n", c.parking_brake ? "true" : "false");
    std::fprintf(f, "  \"hour\": %.3f,\n", sim.tod.hour);
    std::fprintf(f, "  \"weather\": %d,\n", sim.env.weather);
    std::fprintf(f, "  \"camera\": %d,\n", static_cast<int>(sim.cam.mode));
    std::fprintf(f, "  \"rounds\": %d,\n", sim.weapons.rounds);
    std::fprintf(f, "  \"missiles\": %d,\n", sim.weapons.missiles_left);
    std::fprintf(f, "  \"fbw_enabled\": %s,\n", sim.fbw.enabled ? "true" : "false");
    std::fprintf(f, "  \"fbw_mode\": %d,\n", sim.fbw.maneuver_mode);
    std::fprintf(f, "  \"tvc_enabled\": %s,\n", sim.tvc.enabled ? "true" : "false");
    std::fprintf(f, "  \"summary_alt\": %.1f,\n", d.tel.altitude);
    std::fprintf(f, "  \"summary_tas_kmh\": %.1f,\n", d.tel.tas * 3.6);
    std::fprintf(f, "  \"summary_mach\": %.3f\n", d.tel.mach);
    std::fprintf(f, "}\n");
    std::fclose(f);
    return true;
}

SaveSummary peek_save(const std::string& path) {
    SaveSummary s{};
    const std::string p = path.empty() ? default_save_path() : path;
    const std::string src = read_all(p);
    if (src.empty()) return s;
    double ver = 0.0, pn = 0.0, pe = 0.0, fuel = 0.0;
    if (!find_num(src, "version", ver) || ver < 1.0) return s;
    s.valid = true;
    find_num(src, "summary_alt", s.altitude_m);
    find_num(src, "summary_tas_kmh", s.tas_kmh);
    find_num(src, "summary_mach", s.mach);
    find_num(src, "hour", s.hour);
    if (find_num(src, "pos_n", pn)) s.north_km = pn / 1000.0;
    if (find_num(src, "pos_e", pe)) s.east_km = pe / 1000.0;
    if (find_num(src, "fuel", fuel))
        s.fuel_pct = clampd(fuel / std::max(CFG.fuel_capacity, 1.0) * 100.0, 0.0, 100.0);
    return s;
}

bool load_flight(Simulator& sim, const std::string& path) {
    const std::string p = path.empty() ? default_save_path() : path;
    const std::string src = read_all(p);
    if (src.empty()) return false;
    double ver = 0.0;
    if (!find_num(src, "version", ver) || ver < 1.0) return false;

    sim.start(false);

    FlightDynamics& d = sim.dyn;
    Controls& c = sim.controls;
    double v = 0.0;
    if (find_num(src, "t", v)) d.t = v;
    if (find_num(src, "pos_n", v)) d.pos.x = v;
    if (find_num(src, "pos_e", v)) d.pos.y = v;
    if (find_num(src, "pos_d", v)) d.pos.z = v;
    if (find_num(src, "vel_u", v)) d.vel.x = v;
    if (find_num(src, "vel_v", v)) d.vel.y = v;
    if (find_num(src, "vel_w", v)) d.vel.z = v;
    double qw = 1.0, qx = 0.0, qy = 0.0, qz = 0.0;
    if (find_num(src, "qw", qw) && find_num(src, "qx", qx)
        && find_num(src, "qy", qy) && find_num(src, "qz", qz)) {
        d.quat = quat_normalize(Quat{qw, qx, qy, qz});
    }
    if (find_num(src, "p", v)) d.omega.x = v;
    if (find_num(src, "q", v)) d.omega.y = v;
    if (find_num(src, "r", v)) d.omega.z = v;
    if (find_num(src, "fuel", v)) d.fuel = clampd(v, 0.0, CFG.fuel_capacity);
    if (find_num(src, "spool", v)) d.prop.spool = clampd(v, 0.0, 1.0);
    if (find_num(src, "ab_spool", v)) d.prop.ab_spool = clampd(v, 0.0, 1.0);

    if (find_num(src, "throttle", v)) c.throttle = clampd(v, 0.0, 1.0);
    find_bool(src, "afterburner", c.afterburner);
    if (find_num(src, "gear", v)) c.gear = clampd(v, 0.0, 1.0);
    if (find_num(src, "flaps", v)) c.flaps = clampd(v, 0.0, 1.0);
    if (find_num(src, "speedbrake", v)) c.speedbrake = clampd(v, 0.0, 1.0);
    find_bool(src, "parking_brake", c.parking_brake);

    if (find_num(src, "hour", v)) sim.tod.hour = clampd(v, 0.0, 24.0);
    if (find_num(src, "weather", v)) sim.env.set_weather(static_cast<int>(v));
    if (find_num(src, "camera", v))
        sim.cam.mode = static_cast<FlightCamera::Mode>(static_cast<int>(v) % 4);
    if (find_num(src, "rounds", v))
        sim.weapons.rounds = static_cast<int>(clampd(v, 0.0, WeaponSystem::GUN_ROUNDS));
    if (find_num(src, "missiles", v))
        sim.weapons.missiles_left = static_cast<int>(clampd(v, 0.0, WeaponSystem::MISSILE_COUNT));
    find_bool(src, "fbw_enabled", sim.fbw.enabled);
    if (find_num(src, "fbw_mode", v))
        sim.fbw.maneuver_mode = static_cast<int>(clampd(v, 0.0, 2.0));
    find_bool(src, "tvc_enabled", sim.tvc.enabled);

    // Seguridad: no restaurar bajo el suelo por pequenos redondeos
    const double ground = sim.env.terrain.deck_height(d.pos.x, d.pos.y);
    if (-d.pos.z < ground + 2.2) d.pos.z = -(ground + 2.4);

    d.crashed = false;
    d.crash_reason.clear();
    sim.fbw.reset();
    sim.tvc.reset();
    d.prime(sim.controls, sim.tvc);
    sim.notify("PARTIDA CARGADA");
    return true;
}

}  // namespace su57
