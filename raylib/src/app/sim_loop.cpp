#include "app/sim_loop.hpp"

#include <raymath.h>
#include <rlgl.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>

#include "view/pw/pw_assets.hpp"
#include "view/theme.hpp"
#include "view/ui.hpp"

namespace su57 {

Simulator::Simulator()
    : dyn(env), terrain_mesh(env.terrain), airfields(env.terrain),
      mesh_air(build_su57()), mesh_gear(build_gear()) {
    env.set_weather(0);          // cielo despejado por defecto
    // Aqui NO se toca el terreno salvo lo imprescindible: el mundo de 256 km
    // tarda varios segundos en generarse y la pantalla de carga tiene que
    // estar dibujandose. `start(false)` deja el avion en el aire con una
    // posicion fija y no consulta el relieve.
    start(false);
}

// Puntos de interes del escenario. Se construye cuando el mundo ya esta
// generado, desde la pantalla de carga; antes de eso consultar `strip_sites`
// dispararia la generacion entera de golpe.
void Simulator::prepare_contacts() {
    contacts = world_contacts(env.terrain);
    // Las pistas son puntos de interes del mapa igual que el portaaviones:
    // se anaden a la misma lista para que radar y mapa las vean sin saber
    // que existe un modulo de aerodromos.
    for (const Airfield& f : airfields.all())
        contacts.push_back(Contact{f.north, f.east, f.elevation,
                                   Contact::AIRFIELD, f.name});
    weapons.init_sams(env.terrain);
    for (const SamBattery& sb : weapons.sams)
        contacts.push_back(Contact{sb.pos.x, sb.pos.y, -sb.pos.z,
                                   Contact::HOSTILE, sb.label});
}

void Simulator::set_arcade_mode(bool on) {
    arcade_mode = on;
    dyn.arcade_mode = on;
    dyn.prop.arcade_mode = on;
    fbw.arcade_mode = on;
    weapons.arcade_mode = on;
    if (on) {
        if (weapons.missiles_left < WeaponSystem::MISSILE_COUNT_ARCADE)
            weapons.missiles_left = WeaponSystem::MISSILE_COUNT_ARCADE;
        if (weapons.rounds < WeaponSystem::GUN_ROUNDS_ARCADE)
            weapons.rounds = WeaponSystem::GUN_ROUNDS_ARCADE;
    } else {
        weapons.missiles_left = std::min(weapons.missiles_left, WeaponSystem::MISSILE_COUNT);
        weapons.rounds = std::min(weapons.rounds, WeaponSystem::GUN_ROUNDS);
    }
}

void Simulator::start(bool on_runway) {
    dyn.reset(!on_runway);
    fbw.reset();
    tvc.reset();
    trail_.clear();
    vortices_.clear();
    crash_sounded_ = false;
    controls.pitch = controls.roll = controls.yaw = 0.0;
    if (on_runway) {
        controls.gear = 1.0;
        controls.flaps = 1.0;
        controls.throttle = 0.0;
    } else {
        controls.gear = 0.0;
        controls.flaps = 0.0;
        controls.throttle = 0.65;
    }
    // `prime` rellena la telemetria antes del primer paso: sin ella la ley
    // de control arranca leyendo ceros, divide por una presion dinamica
    // ridicula y pega un tiron que puede romper el avion.
    dyn.prime(controls, tvc);
}

// --------------------------------------------------------------------------
// Mandos mantenidos. La palanca tiene inercia: las teclas no son un
// interruptor, mueven un mando que recorre y se autocentra.
void Simulator::handle_input(double dt) {
    Controls& c = controls;
    const double RATE = 3.4;      // velocidad a la que se mueve la palanca
    const double CENTER = 2.6;    // velocidad de autocentrado

    auto axis = [&](double cur, int pos, int neg) {
        const bool p = IsKeyDown(pos), n = IsKeyDown(neg);
        if (p && !n) return move_toward(cur, 1.0, RATE * dt);
        if (n && !p) return move_toward(cur, -1.0, RATE * dt);
        return move_toward(cur, 0.0, CENTER * dt);
    };

    // W = morro abajo, S = morro arriba: como una palanca real, que se
    // empuja hacia delante para picar.
    c.pitch = axis(c.pitch, KEY_S, KEY_W);
    c.roll = axis(c.roll, KEY_D, KEY_A);
    c.yaw = axis(c.yaw, KEY_E, KEY_Q);

    if (IsKeyDown(KEY_UP)) {
        if (c.throttle >= 0.995 && !c.afterburner) {
            c.afterburner = true;
            notify("POSTCOMBUSTION ACTIVA (AB)");
        }
        c.throttle = clampd(c.throttle + 0.55 * dt, 0.0, 1.0);
    }
    if (IsKeyDown(KEY_DOWN)) {
        if (c.afterburner) {
            c.afterburner = false;
            notify("POSTCOMBUSTION APAGADA (MIL)");
        }
        c.throttle = clampd(c.throttle - 0.55 * dt, 0.0, 1.0);
    }
    // Con SHIFT (izq/der) se activa/desactiva postcombustion al soltar si no fue combo (SHIFT+ENTER / SHIFT+R)
    const bool shift_down = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
    if (shift_down && (IsKeyDown(KEY_ENTER) || IsKeyDown(KEY_KP_ENTER) || IsKeyDown(KEY_R)))
        shift_used_combo_ = true;
    if (IsKeyReleased(KEY_LEFT_SHIFT) || IsKeyReleased(KEY_RIGHT_SHIFT)) {
        if (!shift_used_combo_) {
            c.afterburner = !c.afterburner;
            if (c.afterburner) c.throttle = 1.0;
            notify(c.afterburner ? "POSTCOMBUSTION ACTIVA (AB)" : "POSTCOMBUSTION APAGADA");
        }
        shift_used_combo_ = false;
    }
    if (c.throttle < 0.90) c.afterburner = false;
    c.speedbrake = move_toward(c.speedbrake, IsKeyDown(KEY_B) ? 1.0 : 0.0,
                               2.0 * dt);
    c.brakes = move_toward(c.brakes, IsKeyDown(KEY_SPACE) ? 1.0 : 0.0,
                           4.0 * dt);

    // --- Mando / Gamepad (GameSir G7 HE y mandos Xbox/estandar) ------------
    bool gp_gun = false;
    if (gamepad_enabled) {
        int gp = -1;
        for (int i = 0; i < 4; ++i) {
            if (IsGamepadAvailable(i)) { gp = i; break; }
        }
        if (gp >= 0) {
            auto curve = [&](float raw) -> double {
                const double dz = clampd(gamepad_deadzone, 0.01, 0.25);
                const double a = std::fabs(static_cast<double>(raw));
                if (a <= dz) return 0.0;
                const double n = (a - dz) / (1.0 - dz);
                // Curva exponencial suave (precision al centro + mando total al extremo)
                const double curved = n * 0.55 + n * n * n * 0.45;
                const double sgn = (raw >= 0.0f) ? 1.0 : -1.0;
                return clampd(sgn * curved * gamepad_sensitivity, -1.0, 1.0);
            };
            const double lx = curve(GetGamepadAxisMovement(gp, GAMEPAD_AXIS_LEFT_X));
            const double ly = curve(GetGamepadAxisMovement(gp, GAMEPAD_AXIS_LEFT_Y));
            const double pitch_in = gamepad_invert_pitch ? ly : -ly;
            // Respuesta directa 1:1 del stick Hall-Effect (sin arrastre del teclado al soltar)
            const bool kb_roll  = IsKeyDown(KEY_A) || IsKeyDown(KEY_D);
            const bool kb_pitch = IsKeyDown(KEY_W) || IsKeyDown(KEY_S);
            if (!kb_roll)  c.roll  = lx;
            if (!kb_pitch) c.pitch = pitch_in;

            // Bumpers LB / RB = timon de direccion / rueda de morro
            const bool lb = IsGamepadButtonDown(gp, GAMEPAD_BUTTON_LEFT_TRIGGER_1);
            const bool rb = IsGamepadButtonDown(gp, GAMEPAD_BUTTON_RIGHT_TRIGGER_1);
            if (lb || rb) c.yaw = move_toward(c.yaw, (rb ? 1.0 : 0.0) - (lb ? 1.0 : 0.0), 4.5 * dt);

            // Gatillos analogicos Hall Effect: RT = acelerar + AB, LT = frenar / aero-freno
            // En macOS/GLFW un gatillo sin tocar puede reportar 0.0 antes del primer movimiento
            // (y -1.0..+1.0 despues). Auto-detectamos el rango para no activar LT/RT fantasma.
            auto read_trigger = [](float raw, bool& seen_neg) -> double {
                if (raw < -0.25f) seen_neg = true;
                if (seen_neg) return clampd((static_cast<double>(raw) + 1.0) * 0.5, 0.0, 1.0);
                // Antes de ver valores negativos: 0.0 es reposo, >0.06 es pulsacion [0..1]
                if (raw <= 0.06f) return 0.0;
                return clampd(static_cast<double>(raw), 0.0, 1.0);
            };
            const double rt = read_trigger(GetGamepadAxisMovement(gp, GAMEPAD_AXIS_RIGHT_TRIGGER), gp_rt_seen_neg_);
            const double lt = read_trigger(GetGamepadAxisMovement(gp, GAMEPAD_AXIS_LEFT_TRIGGER), gp_lt_seen_neg_);
            if (rt > 0.08) {
                if (c.throttle >= 0.995 && rt > 0.85 && !c.afterburner) {
                    c.afterburner = true;
                    notify("POSTCOMBUSTION ACTIVA (AB)");
                }
                c.throttle = clampd(c.throttle + 0.75 * rt * dt, 0.0, 1.0);
            }
            if (lt > 0.08) {
                if (c.afterburner) {
                    c.afterburner = false;
                    notify("POSTCOMBUSTION APAGADA (MIL)");
                }
                c.throttle = clampd(c.throttle - 0.75 * lt * dt, 0.0, 1.0);
                if (lt > 0.45) {
                    c.speedbrake = move_toward(c.speedbrake, (lt - 0.45) / 0.55, 3.0 * dt);
                    c.brakes = move_toward(c.brakes, (lt - 0.45) / 0.55, 5.0 * dt);
                }
            }

            // Stick derecho: vista libre / orbita (eje Y invertido: arriba mira arriba); R3 centra
            const double rx = curve(GetGamepadAxisMovement(gp, GAMEPAD_AXIS_RIGHT_X));
            const double ry = curve(GetGamepadAxisMovement(gp, GAMEPAD_AXIS_RIGHT_Y));
            if (std::fabs(rx) > 1e-4 || std::fabs(ry) > 1e-4)
                cam.mouse_look(rx * 650.0 * dt, -ry * 520.0 * dt);
            if (IsGamepadButtonPressed(gp, GAMEPAD_BUTTON_RIGHT_THUMB)) cam.center_look();

            // Botones frontales: A = canon, X = misil R-77, Y = camara, B = postcombustion
            gp_gun = IsGamepadButtonDown(gp, GAMEPAD_BUTTON_RIGHT_FACE_DOWN);
            if (IsGamepadButtonPressed(gp, GAMEPAD_BUTTON_RIGHT_FACE_LEFT)) {
                const int m_antes = weapons.missiles_left;
                weapons.launch_missile(dyn);
                if (weapons.missiles_left < m_antes) sound.missile_launch();
            }
            if (IsGamepadButtonPressed(gp, GAMEPAD_BUTTON_RIGHT_FACE_UP)) cam.cycle();
            if (IsGamepadButtonPressed(gp, GAMEPAD_BUTTON_RIGHT_FACE_RIGHT)) {
                c.afterburner = !c.afterburner;
                if (c.afterburner) c.throttle = 1.0;
                notify(c.afterburner ? "POSTCOMBUSTION ACTIVA (AB)" : "POSTCOMBUSTION APAGADA");
            }
            // Cruceta D-Pad: Abajo = tren, Arriba = flaps, Izq = FBW, Der = radar
            if (IsGamepadButtonPressed(gp, GAMEPAD_BUTTON_LEFT_FACE_DOWN)) {
                c.gear = (c.gear > 0.5) ? 0.0 : 1.0;
                sound.gear(c.gear > 0.5);
                notify(c.gear > 0.5 ? "TREN ABAJO" : "TREN ARRIBA");
            }
            if (IsGamepadButtonPressed(gp, GAMEPAD_BUTTON_LEFT_FACE_UP)) {
                c.flaps = (c.flaps > 0.5) ? 0.0 : 1.0;
                notify(c.flaps > 0.5 ? "FLAPS DESPLEGADOS" : "FLAPS ARRIBA");
            }
            if (IsGamepadButtonPressed(gp, GAMEPAD_BUTTON_LEFT_FACE_LEFT)) {
                fbw.maneuver_mode = (fbw.maneuver_mode + 1) % 3;
                static const char* names[3] = {"LIMITADOR NORMAL a<28",
                                               "SUPERMANIOBRA a<42",
                                               "LIMITADOR DESCONECTADO"};
                notify(names[fbw.maneuver_mode]);
            }
            if (IsGamepadButtonPressed(gp, GAMEPAD_BUTTON_LEFT_FACE_RIGHT)) {
                radar.cycle_scale(1);
                notify(TextFormat("RADAR %.1f km", radar.range_m() / 1000.0));
            }
            // Menu/Start = Pausa (o Ajustes desde pausa), View/Back = Panel lateral, L3 = Bengalas (en aire) / Alambrico (en tierra)
            if (IsGamepadButtonPressed(gp, GAMEPAD_BUTTON_MIDDLE_RIGHT)) open_pause = true;
            if (IsGamepadButtonPressed(gp, GAMEPAD_BUTTON_MIDDLE_LEFT)) hud.show_panel = !hud.show_panel;
            if (IsGamepadButtonPressed(gp, GAMEPAD_BUTTON_LEFT_THUMB)) {
                if (!dyn.tel.on_ground) {
                    const int f_antes = weapons.flares_left;
                    weapons.deploy_flares(dyn);
                    if (weapons.flares_left < f_antes) sound.flare();
                } else {
                    show_wireframe = !show_wireframe;
                    notify(show_wireframe ? "VISTA ALAMBRICA" : "MODELO 3D SOLIDO");
                }
            }
        }
    }

    // El canon se dispara con ENTER (sin SHIFT) o boton A del mando.
    weapons.track(dyn, contacts);
    double sam_prox = 0.0;
    for (const SamMissile& sm : weapons.sam_missiles) {
        if (sm.decoyed) continue;
        const double d = glm::length(sm.pos - dyn.pos);
        sam_prox = std::max(sam_prox, clampd(1.0 - d / 1800.0, 0.0, 1.0));
    }
    sound.set_combat_tones(weapons.locked && !dyn.tel.on_ground,
                           weapons.rwr_tracking, weapons.rwr_launch, sam_prox);
    const int balas_antes = weapons.rounds;
    weapons.trigger(((IsKeyDown(KEY_ENTER) || IsKeyDown(KEY_KP_ENTER))
                        && !IsKeyDown(KEY_LEFT_SHIFT) && !IsKeyDown(KEY_RIGHT_SHIFT)) || gp_gun,
                    dyn, dt);
    if (weapons.rounds < balas_antes) sound.gun();
}

void Simulator::key_events() {
    Controls& c = controls;
    if (IsKeyPressed(KEY_ESCAPE)) open_pause = true;
    if (IsKeyPressed(KEY_F9)) quick_save_req = true;
    if (IsKeyPressed(KEY_F3) || IsKeyPressed(KEY_F4)) {
        static const double HOURS[5] = {6.2, 10.0, 15.6, 18.3, 22.0};
        static const char* HNAMES[5] = {"AMANECER", "MANANA", "TARDE DORADA", "ATARDECER", "NOCHE"};
        int best = 0;
        for (int i = 1; i < 5; ++i)
            if (std::fabs(tod.hour - HOURS[i]) < std::fabs(tod.hour - HOURS[best])) best = i;
        best = (best + (IsKeyPressed(KEY_F4) ? 1 : 4)) % 5;
        tod.hour = HOURS[best];
        notify(TextFormat("HORA DEL DIA: %s", HNAMES[best]));
    }
    if (IsKeyPressed(KEY_F1)) show_help = !show_help;
    if (IsKeyPressed(KEY_P)) {
        paused = !paused;
        notify(paused ? "PAUSA" : "REANUDADO");
    }
    if (IsKeyPressed(KEY_LEFT_BRACKET)) {
        time_scale = std::max(0.05, time_scale * 0.5);
        notify("CAMARA LENTA");
    }
    if (IsKeyPressed(KEY_RIGHT_BRACKET)) {
        time_scale = std::min(1.0, time_scale * 2.0);
        notify("TIEMPO NORMAL");
    }
    if (IsKeyPressed(KEY_C)) cam.cycle();
    if (IsKeyPressed(KEY_Z)) cam.center_look();
    if (IsKeyPressed(KEY_H)) show_forces = !show_forces;
    if (IsKeyPressed(KEY_J)) { show_trail = !show_trail; if (!show_trail) trail_.clear(); }
    if (IsKeyPressed(KEY_F7)) {
        show_wind_field = !show_wind_field;
        notify(show_wind_field ? "CAMPO DE VIENTO ON" : "CAMPO DE VIENTO OFF");
    }
    if (IsKeyPressed(KEY_F8)) {
        show_wireframe = !show_wireframe;
        notify(show_wireframe ? "VISTA ALAMBRICA" : "MODELO 3D SOLIDO");
    }
    if (IsKeyPressed(KEY_G)) {
        c.gear = (c.gear > 0.5) ? 0.0 : 1.0;
        sound.gear(c.gear > 0.5);
        notify(c.gear > 0.5 ? "TREN ABAJO" : "TREN ARRIBA");
    }
    if (IsKeyPressed(KEY_V)) c.flaps = (c.flaps > 0.5) ? 0.0 : 1.0;
    if (IsKeyPressed(KEY_SPACE)) {
        if (!dyn.tel.on_ground) {
            // En vuelo: ESPACIO suelta bengalas contra misiles SAM entrantes
            const int f_antes = weapons.flares_left;
            weapons.deploy_flares(dyn);
            if (weapons.flares_left < f_antes) sound.flare();
        } else {
            // En tierra: mantener = freno de rueda, doble pulsacion = estacionamiento
            const double now = GetTime();
            if (c.parking_brake) {
                c.parking_brake = false;
                notify("FRENO DE ESTACIONAMIENTO SUELTO");
            } else if (now - last_space_ < 0.35) {
                c.parking_brake = true;
                notify("FRENO DE ESTACIONAMIENTO PUESTO");
            }
            last_space_ = now;
        }
    }
    if (IsKeyPressed(KEY_F)) {
        fbw.enabled = !fbw.enabled;
        fbw.reset();
        notify(fbw.enabled ? "FBW CONECTADO"
                           : "FBW FUERA · avion inestable");
    }
    if (IsKeyPressed(KEY_X)) {
        fbw.maneuver_mode = (fbw.maneuver_mode + 1) % 3;
        static const char* names[3] = {"LIMITADOR NORMAL a<28",
                                       "SUPERMANIOBRA a<42",
                                       "LIMITADOR DESCONECTADO"};
        notify(names[fbw.maneuver_mode]);
    }
    if (IsKeyPressed(KEY_T)) {
        tvc.enabled = !tvc.enabled;
        notify(tvc.enabled ? "EMPUJE VECTORIAL ON" : "EMPUJE VECTORIAL OFF");
    }
    if (IsKeyPressed(KEY_K)) {
        dyn.prop.failed[0] = !dyn.prop.failed[0];
        notify(dyn.prop.failed[0] ? "MOTOR IZQUIERDO PARADO"
                                  : "MOTOR IZQUIERDO RECUPERADO");
    }
    if (IsKeyPressed(KEY_N)) {
        env.cycle_weather();
        notify(env.weather_name());
    }
    if (IsKeyPressed(KEY_R)) {
        const bool runway = IsKeyDown(KEY_LEFT_SHIFT);
        start(runway);
        notify(runway ? "REINICIO EN CUBIERTA" : "REINICIO EN VUELO");
    }
    // Distancia de renderizado: un anillo mas DUPLICA el alcance, asi que la
    // escala util es esa, no un incremento lineal.
    if (IsKeyPressed(KEY_F5) || IsKeyPressed(KEY_F6)) {
        terrain_mesh.levels = static_cast<int>(clampd(
            terrain_mesh.levels + (IsKeyPressed(KEY_F6) ? 1 : -1),
            TerrainMesh::LEVELS_MIN, TerrainMesh::LEVELS_MAX));
        notify(TextFormat("DISTANCIA DE VISION %.0f km",
                          terrain_mesh.view_distance() / 1000.0));
    }
    // TAB enciende y apaga el panel lateral. El alcance del radar se queda
    // con , y .: una tecla, una cosa. Compartirla obligaba a pulsar TAB para
    // consultar el panel y a perder el ajuste de alcance por el camino.
    if (IsKeyPressed(KEY_TAB)) {
        hud.show_panel = !hud.show_panel;
        notify(hud.show_panel ? "PANEL LATERAL ON" : "PANEL LATERAL OFF");
    }
    if (IsKeyPressed(KEY_COMMA) || IsKeyPressed(KEY_PERIOD)) {
        radar.cycle_scale(IsKeyPressed(KEY_COMMA) ? -1 : 1);
        notify(TextFormat("RADAR %.1f km", radar.range_m() / 1000.0));
    }
    if (IsKeyPressed(KEY_Y)) {
        show_radar = !show_radar;
        notify(show_radar ? "RADAR ON" : "RADAR OFF");
    }
    if (IsKeyPressed(KEY_M)) map.toggle();
    // El misil R-77 se lanza con SHIFT+ENTER o BACKSPACE (y boton X en mando)
    const bool shift_held = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
    if (((IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER)) && shift_held)
        || IsKeyPressed(KEY_BACKSPACE)) {
        if (shift_held) shift_used_combo_ = true;
        const int antes = weapons.missiles_left;
        weapons.launch_missile(dyn);
        if (weapons.missiles_left < antes) sound.missile_launch();
    }
    if (IsKeyPressed(KEY_L)) { weapons.reload(); notify("ARMAMENTO REPUESTO"); }
    // La I queda como alias del panel: quien ya la tenia en los dedos no
    // pierde el gesto, pero la tecla del panel es TAB.
    if (IsKeyPressed(KEY_I)) {
        hud.show_panel = !hud.show_panel;
        notify(hud.show_panel ? "PANEL LATERAL ON" : "PANEL LATERAL OFF");
    }
    if (IsKeyPressed(KEY_U)) {
        fx.clouds.enabled = !fx.clouds.enabled;
        notify(fx.clouds.enabled ? "NUBES ON" : "NUBES OFF");
    }
    if (IsKeyPressed(KEY_F8)) {
        terrain_mesh.haze = !terrain_mesh.haze;
        notify(terrain_mesh.haze ? "BRUMA DE DISTANCIA ON"
                                 : "BRUMA DE DISTANCIA OFF");
    }
    for (int k = 0; k < 4; ++k)
        if (IsKeyPressed(KEY_ONE + k)) {
            hud.page = k;
            hud.panel_scroll = 0.0f;
        }

    // FOV con +/- y con la rueda (o dos dedos en el trackpad)
    if (IsKeyDown(KEY_EQUAL) || IsKeyDown(KEY_KP_ADD)) cam.zoom_fov(-0.6);
    if (IsKeyDown(KEY_MINUS) || IsKeyDown(KEY_KP_SUBTRACT)) cam.zoom_fov(0.6);
    const float wheel = GetMouseWheelMove();
    if (wheel != 0.0f) {
        // Con el mapa abierto, la rueda es del mapa: es lo que el usuario
        // esta mirando, y cambiar el campo de vision detras no se veria.
        // Con el panel lateral delante, la rueda lo recorre (lo hace el HUD).
        if (map.open) map.zoom(wheel);
        else if (hud.show_panel) { /* el HUD la consume */ }
        else if (IsKeyDown(KEY_LEFT_CONTROL)) cam.zoom(wheel * 0.5);
        else cam.zoom_fov(-wheel * 0.5);
    }
    // Ajustes en marcha: F2 u O, o el boton de arriba a la derecha.
    if (IsKeyPressed(KEY_O) || IsKeyPressed(KEY_F2)) open_settings = true;
    const Rectangle btn = settings_button();
    const bool on_btn = CheckCollisionPointRec(GetMousePosition(), btn);
    if (on_btn && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) open_settings = true;

    // La mirilla no debe girar mientras el raton esta sobre el boton: seria
    // imposible pulsarlo sin desviar la vista.
    if (!on_btn && (IsMouseButtonDown(MOUSE_BUTTON_LEFT) || IsCursorHidden())) {
        const Vector2 d = GetMouseDelta();
        cam.mouse_look(d.x, d.y);
    }
}

Rectangle Simulator::settings_button() const {
    return Rectangle{static_cast<float>(GetScreenWidth()) - 120.0f, 26.0f,
                     104.0f, 24.0f};
}

// --------------------------------------------------------------------------
// Un paso de integracion y su registro. Se aisla del reparto de subpasos
// porque el modo por lotes tiene que poder conducir la fisica con un h
// EXACTO: si el paso lo decidiera el reloj de la ventana, dos corridas
// iguales no darian el mismo archivo.
void Simulator::step_once(double h) {
    const bool was_ground = dyn.tel.on_ground;
    fbw.update(h, controls.pitch, controls.roll, controls.yaw,
               dyn.control_state(), dyn.tel.on_ground);
    dyn.step(h, controls, fbw, tvc);
    // La toma de contacto se detecta por el flanco, no por el estado: si se
    // mirara `on_ground` cada paso sonaria un golpe 240 veces por segundo.
    if (!was_ground && dyn.tel.on_ground) sound.touchdown(dyn.tel.vs);
    if (dyn.crashed && !crash_sounded_) {
        sound.crash();
        crash_sounded_ = true;
    }
    if (logger.is_open()) {
        FlightRecord r{};
        const Telemetry& t = dyn.tel;
        r.t = dyn.t;
        r.pos_n = dyn.pos.x; r.pos_e = dyn.pos.y; r.pos_d = dyn.pos.z;
        r.vel_u = dyn.vel.x; r.vel_v = dyn.vel.y; r.vel_w = dyn.vel.z;
        r.qw = dyn.quat.w; r.qx = dyn.quat.x;
        r.qy = dyn.quat.y; r.qz = dyn.quat.z;
        r.p = dyn.omega.x; r.q = dyn.omega.y; r.r = dyn.omega.z;
        r.alpha = t.alpha; r.beta = t.beta;
        r.tas = t.tas; r.cas = t.cas; r.mach = t.mach;
        r.altitude = t.altitude; r.agl = t.agl; r.vs = t.vs;
        r.roll = t.roll; r.pitch = t.pitch; r.yaw = t.yaw;
        r.nx = t.nx; r.ny = t.ny; r.nz = t.nz;
        r.lift = t.lift; r.drag = t.drag; r.thrust = t.thrust;
        r.mass = t.mass; r.fuel = t.fuel;
        r.elevator = fbw.elevator; r.aileron = fbw.aileron;
        r.rudder = fbw.rudder;
        r.flags = (t.on_ground ? 1u : 0u) | (t.stalled ? 2u : 0u)
                  | (t.crashed ? 4u : 0u);
        logger.write(r);
    }
    // Los proyectiles se integran con el MISMO paso que el avion. Si se
    // movieran una vez por fotograma, una bala a 900 m/s daria saltos de 15 m
    // y podria atravesar una ladera sin tocarla.
    weapons.update(h, env.terrain, &dyn);
    if (weapons.kill_event) sound.kill_chime();
    if (weapons.blasts.size() > prev_blasts_) {
        const Blast& newest = weapons.blasts.back();
        const double d = glm::length(newest.pos - dyn.pos);
        const double atten = clampd(1.0 - d / 5500.0, 0.25, 1.0);
        sound.explosion(clampd(newest.power * atten, 0.25, 1.0));
    }
    prev_blasts_ = weapons.blasts.size();

    // Estampido sonico al romper Mach 1.0
    const bool supersonic = (dyn.tel.mach >= 1.0);
    if (supersonic && !was_supersonic_ && dyn.t > 1.5) {
        sound.sonic_boom();
        notify("BARRERA DEL SONIDO - MACH 1.0");
    }
    was_supersonic_ = supersonic;

    // Reabastecimiento y rearmado automatico al aterrizar en portaaviones o pista
    rearm_cd_ = std::max(0.0, rearm_cd_ - h);
    if (dyn.tel.on_ground && !dyn.crashed && dyn.tel.tas < 14.0 && rearm_cd_ <= 0.0
        && env.terrain.on_runway(dyn.pos.x, dyn.pos.y)) {
        const int max_m = arcade_mode ? WeaponSystem::MISSILE_COUNT_ARCADE : WeaponSystem::MISSILE_COUNT;
        const int max_r = arcade_mode ? WeaponSystem::GUN_ROUNDS_ARCADE : WeaponSystem::GUN_ROUNDS;
        if (dyn.fuel < CFG.fuel_capacity * 0.92 || weapons.missiles_left < max_m
            || weapons.rounds < max_r) {
            dyn.fuel = CFG.fuel_capacity;
            weapons.reload();
            rearm_cd_ = 12.0;
            notify("REABASTECIDO Y REARMADO EN BASE");
        }
    }
    if (weapons.player_hit_by_sam && !dyn.crashed) {
        if (arcade_mode) {
            notify("IMPACTO SAM - ESCUDO ARCADE ACTIVO");
            sound.crash();
        } else {
            dyn.crashed = true;
            dyn.crash_reason = "Impacto de misil antiaereo SAM";
            dyn.tel.crashed = true;
            dyn.tel.crash_reason = dyn.crash_reason;
            sound.crash();
            crash_sounded_ = true;
        }
    }
}

// Reparto de subpasos del bucle de fotogramas: `steps = int(dt/SIM_DT) + 1`,
// acotado a MAX_SUBSTEPS.
void Simulator::physics(double dt) {
    int steps = static_cast<int>(dt / SIM_DT) + 1;
    steps = std::min(steps, MAX_SUBSTEPS);
    const double h = dt / steps;
    for (int i = 0; i < steps; ++i) {
        step_once(h);
        if (dyn.crashed) break;
    }
}

void Simulator::update(double frame_dt) {
    key_events();
    handle_input(frame_dt);
    if (!paused) {
        const double dt = frame_dt * time_scale;
        physics(dt);
        message_t = std::max(0.0, message_t - frame_dt);
        // Traza de la trayectoria: un punto cada 0.12 s
        trail_acc_ += dt;
        if (show_trail && trail_acc_ > 0.12) {
            trail_acc_ = 0.0;
            trail_.push_back(dyn.pos);
            if (trail_.size() > 700) trail_.erase(trail_.begin());
        }
        // Estelas de condensacion en puntas de ala (alto G o alto alfa)
        for (VortexNode& v : vortices_) v.strength = std::max(0.0, v.strength - dt * 1.15);
        while (!vortices_.empty() && vortices_.front().strength <= 0.01)
            vortices_.erase(vortices_.begin());
        vortex_acc_ += dt;
        const double g_load = std::max(0.0, (std::fabs(dyn.tel.nz) - 2.6) / 3.5);
        const double a_load = std::max(0.0, (std::fabs(dyn.tel.alpha) - 10.0 * D2R) / (14.0 * D2R));
        const double hum = clampd(1.0 - dyn.tel.altitude / 9000.0, 0.0, 1.0);
        const double vstr = clampd(std::max(g_load, a_load) * hum * (dyn.tel.tas > 85.0 ? 1.0 : 0.0), 0.0, 1.0);
        if (vortex_acc_ > 0.025) {
            vortex_acc_ = 0.0;
            if (vstr > 0.06) {
                const Mat3 C = quat_to_dcm(dyn.quat);
                const Vec3 tipL = dyn.pos + dcm_mul_T(C, Vec3{-4.25, -7.05, -0.25});
                const Vec3 tipR = dyn.pos + dcm_mul_T(C, Vec3{-4.25,  7.05, -0.25});
                vortices_.push_back(VortexNode{tipL, tipR, vstr});
                if (vortices_.size() > 55) vortices_.erase(vortices_.begin());
            }
        }
    }
    // SONIDO: se actualiza con el reloj del dibujo, porque el audio va por
    // cuadro y no por paso de fisica. Va despues de la camara: la
    // directividad se mide desde el ojo hasta el avion, y orbitar debe
    // cambiar el timbre, no solo el volumen.
    //
    // IA: los adversarios se integran con el MISMO step_once que el jugador,
    // para que esten sujetos a la misma fisica. Iria en physics(), no aqui.
    //   for (Fighter& f : enemies) {
    //       ai.update(dt, f, dyn);
    //       f.fbw.update(h, f.controls.pitch, f.controls.roll,
    //                    f.controls.yaw, f.dyn.control_state(),
    //                    f.dyn.tel.on_ground);
    //       f.dyn.step(h, f.controls, f.fbw, f.tvc);
    //   }
    tod.update(frame_dt);
    cam.set_shake(dyn.tel.nz, dyn.tel.qbar);
    cam.set_speed(dyn.tel.tas);
    cam.update(frame_dt, dyn.pos, dyn.quat, dyn.tel.v_ned);
    SoundListener ear;
    ear.cockpit = cam.mode == FlightCamera::COCKPIT;
    ear.gear_down = controls.gear > 0.5;
    ear.speedbrake = controls.speedbrake > 0.05;
    const Vec3 eye = from_rl(cam.cam.position);
    const Vec3 rel = eye - dyn.pos;
    ear.distance = glm::length(rel);
    if (ear.distance > 1e-3) {
        const Vec3 u = rel / ear.distance;
        const Vec3 fwd = dcm_mul_T(quat_to_dcm(dyn.quat), Vec3{1.0, 0.0, 0.0});
        const double along = glm::dot(u, fwd);
        ear.directivity = clampd(along, 0.0, 1.0);
        ear.rear = clampd(-along, 0.0, 1.0);
        // Doppler solo cuando la camara no vuela con el avion: en persecucion
        // y en cabina la fuente y el oyente se mueven juntos.
        if (!ear.cockpit && cam.mode != FlightCamera::CHASE) {
            const double vr = glm::dot(dyn.tel.v_ned, u);
            ear.doppler = clampd(340.0 / (340.0 - vr), 0.80, 1.25);
        }
    }
    sound.update(dyn.tel, frame_dt, controls.throttle, dyn.tel.ab, ear);
    // La meteorologia se actualiza con el reloj del DIBUJO, no con el de la
    // fisica: no influye en el avion, solo se mira. Y la lluvia se ancla al
    // ojo, que puede estar a 50 m del avion en camara de persecucion.
    fx.update(frame_dt, env, dyn.pos, from_rl(cam.cam.position), dyn.tel.v_ned);
}

}  // namespace su57

// ==========================================================================
namespace su57 {

// Cielo: degradado del cenit al horizonte. Se dibuja en 2D detras de todo,
// porque un skybox real no aporta nada cuando el color solo depende de la
// elevacion de la mirada.
static void draw_sky(const TimeOfDay& tod, double altitude, double cover,
                     int w, int h) {
    auto col = sky_column(tod, altitude);
    // Un manto de nubes dispersa la luz en TODAS las direcciones. Deja de
    // dominar la dispersion de Rayleigh, que es la que hace el cielo azul, y
    // pasa a dominar la dispersion de Mie en las gotas, que es neutra en
    // color. Por eso un cielo cubierto es gris luminoso y no azul palido: no
    // es que se "apague" el azul, es que otro mecanismo lo sustituye.
    if (cover > 0.01) {
        const double k = clampd(cover, 0.0, 1.0) * 0.88;
        const double g = 34.0 + 158.0 * tod.daylight();
        for (SkyColor& c : col) {
            c.r = c.r * (1.0 - k) + g * k;
            c.g = c.g * (1.0 - k) + g * 1.01 * k;
            c.b = c.b * (1.0 - k) + g * 1.05 * k;
        }
    }
    const int bands = static_cast<int>(col.size());
    const float bh = static_cast<float>(h) / bands + 1.0f;
    for (int i = 0; i < bands; ++i) {
        const Color c{static_cast<unsigned char>(col[i].r),
                      static_cast<unsigned char>(col[i].g),
                      static_cast<unsigned char>(col[i].b), 255};
        DrawRectangle(0, static_cast<int>(i * static_cast<float>(h) / bands),
                      w, static_cast<int>(bh) + 1, c);
    }
}

// Portaaviones clase Almirante Kuznetsov: casco con obra viva roja, rampa
// ski-jump en proa, pista angulada con cables de frenado, deflectores de
// chorro (JBD), ascensores, isla multinivel con radar giratorio, estela de
// espuma y sistema optico de apontaje (OLS).
void Simulator::draw_carrier() {
    const double L = Terrain::CARRIER_LEN, W = Terrain::CARRIER_HALF_W;
    const double z = -Terrain::CARRIER_DECK;
    const double day = clampd(tod.daylight(), 0.0, 1.0);
    const double k = 0.30 + 0.70 * day;
    auto tint = [k](int r, int g, int b, unsigned char a = 255) {
        return Color{static_cast<unsigned char>(clampd(r * k + 5, 0, 255)),
                     static_cast<unsigned char>(clampd(g * k + 6, 0, 255)),
                     static_cast<unsigned char>(clampd(b * k + 7, 0, 255)), a};
    };
    auto quad = [](const Vec3& c, const Vec3& u, const Vec3& v, Color col) {
        const Vec3 a = c - u - v, b = c + u - v, d = c + u + v, e = c - u + v;
        DrawTriangle3D(to_rl(a), to_rl(b), to_rl(d), col);
        DrawTriangle3D(to_rl(a), to_rl(d), to_rl(e), col);
        DrawTriangle3D(to_rl(a), to_rl(d), to_rl(b), col);
        DrawTriangle3D(to_rl(a), to_rl(e), to_rl(d), col);
    };
    auto box = [&](const Vec3& c, double hx, double hy, double hz, Color top, Color side) {
        quad(c + Vec3{0, 0, -hz}, Vec3{hx, 0, 0}, Vec3{0, hy, 0}, top);
        quad(c + Vec3{0,  hy, 0}, Vec3{hx, 0, 0}, Vec3{0, 0, hz}, side);
        quad(c + Vec3{0, -hy, 0}, Vec3{hx, 0, 0}, Vec3{0, 0, hz}, side);
        quad(c + Vec3{ hx, 0, 0}, Vec3{0, hy, 0}, Vec3{0, 0, hz}, side);
        quad(c + Vec3{-hx, 0, 0}, Vec3{0, hy, 0}, Vec3{0, 0, hz}, side);
    };

    const Color cubierta = tint(44, 48, 54);
    const Color pintura  = tint(216, 220, 210);
    const Color amarillo = tint(232, 190, 38);
    const Color rojo     = tint(180, 42, 36);
    const Color casco    = tint(52, 58, 66);
    const Color obra_viva= tint(118, 36, 32);
    const Color acero    = tint(74, 80, 88);
    const Color vidrio   = tint(24, 38, 48);

    // --- Casco con obra viva roja y popa acorazada -------------------------
    const double hull = 18.0;
    const double red_h = 3.8;
    for (int s = -1; s <= 1; s += 2) {
        // Costado gris naval superior
        quad(Vec3{L * 0.5 - 30.0, s * W, z + (hull - red_h) * 0.5},
             Vec3{L * 0.5 + 30.0, 0.0, 0.0}, Vec3{0.0, 0.0, (hull - red_h) * 0.5}, casco);
        // Franja roja antifouling en linea de flotacion
        quad(Vec3{L * 0.5 - 30.0, s * (W - 0.8), z + hull - red_h * 0.5},
             Vec3{L * 0.5 + 30.0, 0.0, 0.0}, Vec3{0.0, 0.0, red_h * 0.5}, obra_viva);
        // Pasarela lateral de cubierta (catwalk)
        quad(Vec3{L * 0.5 - 28.0, s * (W + 1.8), z + 1.2},
             Vec3{L * 0.5 + 24.0, 0.0, 0.0}, Vec3{0.0, 1.8, 0.0}, acero);
    }
    // Espejo de popa
    quad(Vec3{-60.0, 0.0, z + hull * 0.5}, Vec3{0.0, W, 0.0}, Vec3{0.0, 0.0, hull * 0.5}, tint(36, 40, 46));
    // Estela de espuma blanca detras de la popa
    const double wake_pulse = 0.85 + 0.15 * std::sin(GetTime() * 2.2);
    quad(Vec3{-145.0, 0.0, z + hull - 0.15}, Vec3{85.0, 0.0, 0.0},
         Vec3{0.0, W * 0.72 * wake_pulse, 0.0}, Color{215, 228, 238, static_cast<unsigned char>(95 * k + 25)});
    quad(Vec3{-240.0, 0.0, z + hull - 0.12}, Vec3{70.0, 0.0, 0.0},
         Vec3{0.0, W * 0.45, 0.0}, Color{200, 218, 232, static_cast<unsigned char>(55 * k + 15)});

    // --- Cubierta de vuelo principal ---------------------------------------
    quad(Vec3{L * 0.5 - 30.0, 0.0, z}, Vec3{L * 0.5 + 30.0, 0.0, 0.0},
         Vec3{0.0, W, 0.0}, cubierta);

    // --- Rampa ski-jump de proa (14 grados, firma del Almirante Kuznetsov) --
    {
        const double x0 = L, x1 = L + 34.0;
        const double w0 = W, w1 = W * 0.62;
        const double z1 = z - 5.2;
        const Vec3 p0L{x0, -w0, z}, p0R{x0, w0, z};
        const Vec3 p1L{x1, -w1, z1}, p1R{x1, w1, z1};
        DrawTriangle3D(to_rl(p0L), to_rl(p1L), to_rl(p1R), tint(50, 54, 60));
        DrawTriangle3D(to_rl(p0L), to_rl(p1R), to_rl(p0R), tint(50, 54, 60));
        // Costados de la rampa hasta el agua
        DrawTriangle3D(to_rl(p0L), to_rl(p1L), to_rl({x1, -w1, z + hull}), casco);
        DrawTriangle3D(to_rl(p0L), to_rl({x1, -w1, z + hull}), to_rl({x0, -w0, z + hull}), casco);
        DrawTriangle3D(to_rl(p0R), to_rl({x1, w1, z + hull}), to_rl(p1R), casco);
        DrawTriangle3D(to_rl(p0R), to_rl({x0, w0, z + hull}), to_rl({x1, w1, z + hull}), casco);
        // Proa delantera cerrada
        quad(Vec3{x1, 0.0, (z1 + z + hull) * 0.5}, Vec3{0.0, w1, 0.0},
             Vec3{0.0, 0.0, (z + hull - z1) * 0.5}, casco);
    }

    // --- Pista angulada 9 grados + marcas reglamentarias -------------------
    const double ang = 9.0 * D2R, t = std::tan(ang);
    const Vec3 ax{1.0, -t, 0.0};
    const double la = L - 30.0;
    for (double off : {-14.5, 14.5}) {
        quad(Vec3{-30.0 + la * 0.5, off - (la * 0.5) * t, z - 0.07},
             ax * (la * 0.5), Vec3{0.0, 0.75, 0.0}, pintura);
        quad(Vec3{-30.0 + la * 0.5, off * 1.12 - (la * 0.5) * t, z - 0.07},
             ax * (la * 0.5), Vec3{0.0, 0.40, 0.0}, rojo);
    }
    for (double d = 0.0; d < la; d += 24.0)
        quad(Vec3{-30.0 + d + 6.5, -(d + 6.5) * t, z - 0.07},
             ax * 6.5, Vec3{0.0, 0.55, 0.0}, pintura);

    // --- Cables de frenado y deflectores de chorro (JBD) -------------------
    for (double x : {62.0, 78.0, 94.0, 110.0})
        quad(Vec3{x, -x * t, z - 0.11}, Vec3{0.35, 0.0, 0.0},
             Vec3{0.0, 15.5, 0.0}, tint(190, 68, 44));
    for (double off : {-15.0, 11.0}) {
        // Lineas de lanzamiento de proa hacia el ski-jump
        quad(Vec3{L * 0.65, off, z - 0.07}, Vec3{L * 0.32, 0.0, 0.0},
             Vec3{0.0, 0.6, 0.0}, amarillo);
        // Deflector de chorro (JBD) levantado detras de la posicion de despegue
        quad(Vec3{L * 0.34, off, z - 1.3}, Vec3{2.4, 0.0, -1.2},
             Vec3{0.0, 4.2, 0.0}, acero);
    }
    // Dos ascensores de aeronaves a estribor
    for (double ex : {L * 0.16, L * 0.66})
        quad(Vec3{ex, W - 4.0, z - 0.05}, Vec3{11.0, 0.0, 0.0},
             Vec3{0.0, 7.5, 0.0}, tint(56, 62, 70));

    // --- Isla multinivel a estribor con puente, chimenea y radar -----------
    const Vec3 isla{L * 0.42, W - 8.5, z};
    // Base blindada de la isla
    box(isla + Vec3{0.0, 0.0, -6.5}, 27.0, 7.5, 6.5, tint(68, 74, 82), tint(58, 64, 72));
    // Segundo nivel (puente de mando con ventanales iluminados + radomo)
    box(isla + Vec3{4.0, 0.0, -15.5}, 15.0, 5.8, 3.2, tint(82, 88, 96), tint(64, 70, 78));
    const Color puente_luz{46, 118, 138, 255};
    quad(isla + Vec3{19.15, 0.0, -15.8}, Vec3{0.0, 4.8, 0.0}, Vec3{0.0, 0.0, 1.4}, puente_luz);
    quad(isla + Vec3{4.0, -5.95, -15.8}, Vec3{11.0, 0.0, 0.0}, Vec3{0.0, 0.0, 1.4}, puente_luz);
    quad(isla + Vec3{-11.15, 0.0, -15.8}, Vec3{0.0, 4.4, 0.0}, Vec3{0.0, 0.0, 1.3}, puente_luz);
    // Paneles de radar phased-array + radomo esferico de comunicaciones
    quad(isla + Vec3{19.2, 0.0, -10.6}, Vec3{0.0, 3.8, 0.0}, Vec3{0.0, 0.0, 2.2}, tint(118, 126, 136));
    DrawSphereEx(to_rl(isla + Vec3{11.0, 0.0, -20.2}), 2.1f, 8, 10, tint(172, 178, 186));
    // Chimenea con remate negro
    box(isla + Vec3{-14.0, 0.0, -15.0}, 7.0, 4.8, 4.5, tint(26, 28, 32), tint(54, 58, 66));
    // Mastil principal + barra de radar giratoria + luz roja de baliza
    const Vec3 mast_top = isla + Vec3{2.0, 0.0, -35.0};
    DrawCylinderEx(to_rl(isla + Vec3{2.0, 0.0, -18.5}), to_rl(mast_top),
                   1.4f, 0.55f, 8, tint(105, 110, 118));
    const double rad_ang = GetTime() * 2.1;
    const Vec3 rdir{std::cos(rad_ang) * 5.2, std::sin(rad_ang) * 5.2, 0.0};
    DrawCylinderEx(to_rl(mast_top - rdir), to_rl(mast_top + rdir),
                   0.55f, 0.55f, 6, tint(175, 182, 190));
    DrawSphereEx(to_rl(mast_top + Vec3{0.0, 0.0, -1.2}), 0.65f, 6, 8, Color{255, 55, 42, 255});

    // --- Sistema optico de apontaje (OLS "meatball" montado en su bastidor) -
    const Vec3 ols{44.0, -W + 1.8, z - 2.6};
    box(ols + Vec3{0.35, 0.0, 0.4}, 0.35, 3.8, 1.5, tint(26, 30, 36), tint(22, 26, 30));
    DrawSphereEx(to_rl(ols), 0.55f, 6, 8, Color{255, 195, 40, 255});
    for (double dy : {-2.6, -1.5, 1.5, 2.6})
        DrawSphereEx(to_rl(ols + Vec3{0.0, dy, 0.0}), 0.38f, 5, 6, Color{50, 255, 130, 255});

    // --- Luces de cubierta (atardecer / noche) ------------------------------
    if (!(tod.daylight() < 0.48)) return;
    std::vector<std::pair<Vec3, Color>> luces;
    for (double d = -50.0; d <= L + 25.0; d += 22.0) {
        luces.push_back({Vec3{d, -W + 1.0, z - 0.9}, Color{255, 240, 200, 255}});
        luces.push_back({Vec3{d,  W - 1.0, z - 0.9}, Color{255, 240, 200, 255}});
    }
    for (double d = 0.0; d < la; d += 18.0)
        luces.push_back({Vec3{-30.0 + d, -(-30.0 + d) * t, z - 0.5},
                         Color{120, 205, 255, 255}});
    // Luz roja en tope del mastil
    luces.push_back({mast_top + Vec3{0.0, 0.0, -1.5}, Color{255, 48, 36, 255}});
    BeginBlendMode(BLEND_ADDITIVE);
    for (const auto& l : luces)
        DrawSphereEx(to_rl(l.first), 2.8f, 4, 6,
                     Color{l.second.r, l.second.g, l.second.b, 64});
    EndBlendMode();
    for (const auto& l : luces)
        DrawSphereEx(to_rl(l.first), 0.75f, 4, 6, l.second);
}

// Campo de viento (F7): rejilla de flechas que apuntan en la direccion del
// aire local, con longitud proporcional a su velocidad. El viento deja de
// ser invisible.
void Simulator::draw_wind_field() {
    const Vec3 w = dyn.tel.wind_ned;
    const double speed = glm::length(w);
    if (speed < 0.3) return;
    const Vec3 dir = w / speed;
    const double len = clampd(speed * 3.0, 8.0, 60.0);
    const Color col = theme::C_WIND;
    const double S = 100.0;      // 100 m entre nodos, como se pidio
    // La rejilla se ancla a multiplos de S para que no "nade" con el avion
    const double bn = std::floor(dyn.pos.x / S) * S;
    const double be = std::floor(dyn.pos.y / S) * S;
    const double bd = std::floor(dyn.pos.z / S) * S;
    for (int i = -2; i <= 2; ++i)
        for (int j = -2; j <= 2; ++j)
            for (int k = -2; k <= 2; ++k) {
                const Vec3 p{bn + i * S, be + j * S, bd + k * S};
                draw_arrow(p, p + dir * len, col);
            }
}

void Simulator::draw_forces() {
    const Telemetry& t = dyn.tel;
    // Escala en "metros de flecha por peso": una fuerza igual al peso mide
    // siempre lo mismo, asi se comparan sin importar la velocidad.
    const double SCALE = 15.0 / std::max(t.weight, 1.0);
    struct FV { Vec3 v; Color c; };
    const FV items[6] = {
        {t.F_lift_ned, theme::C_LIFT},   {t.F_drag_ned, theme::C_DRAG},
        {t.F_thrust_ned, theme::C_THRUST}, {t.F_weight_ned, theme::C_WEIGHT},
        {t.F_centripetal_ned, theme::C_CENTRI}, {t.F_net_ned, theme::C_NET}};
    for (const FV& f : items) {
        if (glm::length(f.v) < 1.0) continue;
        draw_arrow(dyn.pos, dyn.pos + f.v * SCALE, f.c);
    }
    draw_arrow(dyn.pos, dyn.pos + t.v_ned * 0.07, theme::C_VEL);
}

// Mas alla de la malla el mundo no se acaba: sigue el mar hasta el horizonte.
// Sin esto el terreno termina en un borde recto y todo lo de detras es color
// de cielo, que es lo que hacia imposible distinguir el suelo.
//
// Es un ANILLO, no un plano completo, y la razon es el z-buffer. Un plano
// entero pasaria por debajo de toda la malla, separado de ella por unos pocos
// metros; a 20 km de distancia la resolucion en profundidad de un buffer de
// 24 bits ronda la decena de metros, asi que los dos poligonos se disputan
// cada pixel y el mar lejano acaba tapando el terreno cercano a manchas. Al
// empezar el anillo justo donde la malla acaba, no hay solapamiento que
// disputar. Donde si se rozan, en las esquinas del cuadrado, los dos ya
// tienen el mismo color de bruma y el empate no se ve.
void Simulator::draw_horizon() {
    const double r0 = terrain_mesh.view_distance() * 0.98;
    const double r1 = cam.far_plane * 0.97;
    if (r1 <= r0) return;
    const SkyColor h = sky_column(tod, dyn.tel.altitude).back();
    const Color c{static_cast<unsigned char>(clampd(h.r, 0, 255)),
                  static_cast<unsigned char>(clampd(h.g, 0, 255)),
                  static_cast<unsigned char>(clampd(h.b, 0, 255)), 255};
    const double n = dyn.pos.x, e = dyn.pos.y, z = SEA_LEVEL + 1.0;
    constexpr int N = 48;
    for (int i = 0; i < N; ++i) {
        const double a0 = 2.0 * M_PI * i / N, a1 = 2.0 * M_PI * (i + 1) / N;
        const Vec3 p0{n + r0 * std::cos(a0), e + r0 * std::sin(a0), z};
        const Vec3 p1{n + r0 * std::cos(a1), e + r0 * std::sin(a1), z};
        const Vec3 p2{n + r1 * std::cos(a1), e + r1 * std::sin(a1), z};
        const Vec3 p3{n + r1 * std::cos(a0), e + r1 * std::sin(a0), z};
        // Las dos orientaciones: el mar se ve desde arriba casi siempre, pero
        // tambien desde abajo en un tonel o al pasar bajo el nivel del mar en
        // el valle del rio, y el descarte de caras traseras lo borraria.
        DrawTriangle3D(to_rl(p0), to_rl(p1), to_rl(p2), c);
        DrawTriangle3D(to_rl(p0), to_rl(p2), to_rl(p3), c);
        DrawTriangle3D(to_rl(p0), to_rl(p2), to_rl(p1), c);
        DrawTriangle3D(to_rl(p0), to_rl(p3), to_rl(p2), c);
    }
}

// Trazadoras, misiles y contactos. Las balas se dibujan como un SEGMENTO
// entre su posicion anterior y la actual, no como un punto: a 900 m/s un
// punto por fotograma seria una sucesion de motas inconexas, mientras que el
// segmento es la estela que el ojo ve de verdad.
// Resplandor aditivo a lo largo de un segmento.
//
// La mezcla ADITIVA es la que corresponde a la luz: dos fuentes que se
// solapan suman brillo, no se tapan la una a la otra. Es literalmente lo que
// hace un sensor al integrar fotones, y por eso el nucleo de una trazadora
// se ve blanco aunque el material emita naranja: el centro recibe la suma de
// todas las capas y satura.
//
// Capas de radio creciente y alfa decreciente aproximan la caida del brillo
// alrededor de la fuente, que es lo que se percibe como "glow".
static void glow_segment(const Vec3& a, const Vec3& b, double radius,
                         Color col, int layers = 3, double alpha = 1.0) {
    const Vector3 ra = to_rl(a), rb = to_rl(b);
    BeginBlendMode(BLEND_ADDITIVE);
    for (int i = layers; i >= 1; --i) {
        const float r = static_cast<float>(radius * i);
        const double k = alpha * std::pow(1.0 - (i - 1.0) / layers, 2.0) * 0.85;
        DrawCylinderEx(ra, rb, r, r, 6,
                       Color{col.r, col.g, col.b,
                             static_cast<unsigned char>(clampd(col.a * k,
                                                               0, 255))});
    }
    EndBlendMode();
}

void Simulator::draw_weapons() {
    // --- PASADA 1: GEOMETRIA OPACA (con Z-buffer activo, sin parpadeo) ----
    rlEnableDepthMask();
    for (const Missile& m : weapons.missiles) {
        const double v = glm::length(m.vel);
        if (v <= 1.0) continue;
        const Vec3 d = m.vel / v;

        // Cuerpo solido del R-77 (3.6 m): fuselaje blanco, banda roja y radomo oscuro
        const Vec3 tail = m.pos - d * 1.85;
        const Vec3 band0 = m.pos + d * 0.55;
        const Vec3 band1 = m.pos + d * 0.85;
        const Vec3 nose = m.pos + d * 1.75;
        DrawCylinderEx(to_rl(tail), to_rl(band0), 0.16f, 0.16f, 10,
                       Color{224, 228, 234, 255});
        DrawCylinderEx(to_rl(band0), to_rl(band1), 0.165f, 0.165f, 10,
                       Color{205, 58, 46, 255});
        DrawCylinderEx(to_rl(band1), to_rl(nose), 0.16f, 0.02f, 10,
                       Color{62, 68, 76, 255});
        // Aletas de control en cruz (rejilla trasera + aletas medias)
        const Vec3 ref = (std::fabs(d.z) < 0.9) ? Vec3{0.0, 0.0, 1.0}
                                                : Vec3{1.0, 0.0, 0.0};
        Vec3 p1 = glm::cross(d, ref);
        p1 /= std::max(glm::length(p1), 1e-6);
        const Vec3 p2 = glm::cross(d, p1);
        for (const Vec3& ax : {p1, -p1, p2, -p2}) {
            DrawTriangle3D(to_rl(tail), to_rl(tail + ax * 0.46),
                           to_rl(tail + d * 0.85), Color{140, 146, 156, 255});
            DrawTriangle3D(to_rl(tail + d * 0.85), to_rl(tail + ax * 0.46),
                           to_rl(tail), Color{140, 146, 156, 255});
        }
    }

    // --- Cazas enemigos Bandidos 3D (ala delta oscura + derivas + estela) --
    for (const Bandit& bd : weapons.bandits) {
        if (!bd.alive) continue;
        const double d = glm::length(bd.pos - dyn.pos);
        if (d > terrain_mesh.view_distance()) continue;
        const double v = glm::length(bd.vel);
        if (v < 1.0) continue;
        const Vec3 fwd = bd.vel / v;
        const Vec3 world_up{0.0, 0.0, -1.0};
        Vec3 right = glm::cross(fwd, world_up);
        const double rn = glm::length(right);
        right = (rn > 1e-4) ? (right / rn) : Vec3{0.0, 1.0, 0.0};
        Vec3 up = glm::cross(right, fwd);
        // Aplicar alabeo real de viraje
        const double cb = std::cos(bd.bank), sb = std::sin(bd.bank);
        const Vec3 wing_r = right * cb + up * sb;
        const Vec3 fin_u  = up * cb - right * sb;

        const Vec3 nose = bd.pos + fwd * 9.5;
        const Vec3 tail = bd.pos - fwd * 8.5;
        const Vec3 wing_root = bd.pos + fwd * 1.5;
        const Vec3 wL = bd.pos - fwd * 4.5 - wing_r * 6.8;
        const Vec3 wR = bd.pos - fwd * 4.5 + wing_r * 6.8;
        const Vec3 tL = tail + fin_u * 2.4 - wing_r * 1.4;
        const Vec3 tR = tail + fin_u * 2.4 + wing_r * 1.4;

        // Fuselaje y alas delta en gris grafito con marcas carmesi
        DrawCylinderEx(to_rl(tail), to_rl(bd.pos + fwd * 5.0), 0.95f, 0.85f, 8, Color{58, 62, 70, 255});
        DrawCylinderEx(to_rl(bd.pos + fwd * 5.0), to_rl(nose), 0.85f, 0.08f, 8, Color{42, 46, 54, 255});
        DrawTriangle3D(to_rl(wing_root), to_rl(wL), to_rl(tail), Color{72, 76, 84, 255});
        DrawTriangle3D(to_rl(wing_root), to_rl(tail), to_rl(wL), Color{48, 52, 60, 255});
        DrawTriangle3D(to_rl(wing_root), to_rl(tail), to_rl(wR), Color{72, 76, 84, 255});
        DrawTriangle3D(to_rl(wing_root), to_rl(wR), to_rl(tail), Color{48, 52, 60, 255});
        // Derivas dobles inclinadas con punta roja agresora
        DrawTriangle3D(to_rl(bd.pos - fwd * 4.0 - wing_r * 1.1), to_rl(tL), to_rl(tail - wing_r * 1.1), Color{165, 42, 38, 255});
        DrawTriangle3D(to_rl(bd.pos - fwd * 4.0 + wing_r * 1.1), to_rl(tail + wing_r * 1.1), to_rl(tR), Color{165, 42, 38, 255});
    }

    // --- Baterias antiaereas SAM 3D (vehiculo + lanzador + radar giratorio) ---
    for (const SamBattery& sb : weapons.sams) {
        if (!sb.alive) continue;
        const double d = glm::length(sb.pos - dyn.pos);
        if (d > terrain_mesh.view_distance()) continue;
        const Vector3 base = to_rl(sb.pos);
        DrawCube(Vector3{base.x, base.y + 1.8f, base.z}, 5.4f, 3.2f, 9.2f, Color{62, 72, 54, 255});
        const Vector3 rack0{base.x, base.y + 3.6f, base.z - 1.2f};
        const Vector3 rack1{base.x, base.y + 8.0f, base.z + 2.8f};
        DrawCylinderEx(rack0, rack1, 1.35f, 1.25f, 6, Color{84, 92, 74, 255});
        const Vector3 mast{base.x, base.y + 10.5f, base.z - 2.4f};
        DrawCylinderEx(Vector3{base.x, base.y + 3.4f, base.z - 2.4f}, mast, 0.45f, 0.35f, 6, Color{96, 102, 92, 255});
        const float rx = static_cast<float>(std::cos(sb.radar_angle)) * 3.6f;
        const float rz = static_cast<float>(std::sin(sb.radar_angle)) * 3.6f;
        DrawCylinderEx(Vector3{mast.x - rx, mast.y, mast.z - rz},
                       Vector3{mast.x + rx, mast.y, mast.z + rz},
                       0.65f, 0.65f, 6, sb.tracking ? Color{230, 70, 50, 255} : Color{165, 172, 160, 255});
    }

    // Contactos del escenario: un rombo vertical sobre cada uno
    for (const Contact& c : contacts) {
        if (c.kind == Contact::WAYPOINT) continue;
        const Vec3 p = c.pos_ned();
        const double d = glm::length(p - dyn.pos);
        if (d > terrain_mesh.view_distance()) continue;
        const double s = clampd(d * 0.02, 12.0, 260.0);
        const Color col = (c.kind == Contact::HOSTILE) ? theme::RED_
                        : (c.kind == Contact::NEUTRAL ? theme::CYAN_
                                                      : theme::STRUCTURE);
        const Vec3 up{0.0, 0.0, -s}, a{s * 0.5, 0.0, 0.0}, b{0.0, s * 0.5, 0.0};
        DrawLine3D(to_rl(p), to_rl(p + up), col);
        DrawLine3D(to_rl(p + up - a), to_rl(p + up - b), col);
        DrawLine3D(to_rl(p + up - b), to_rl(p + up + a), col);
        DrawLine3D(to_rl(p + up + a), to_rl(p + up + b), col);
        DrawLine3D(to_rl(p + up + b), to_rl(p + up - a), col);
    }

    // --- PASADA 2: EFECTOS TRANSLUCIDOS / ADITIVOS (sin escribir Z) -------
    rlDisableDepthMask();
    // --- Trazadoras -------------------------------------------------------
    for (const Bullet& b : weapons.bullets) {
        const double f = clampd(1.0 - b.t / Bullet::LIFE, 0.0, 1.0);
        const Color hot{255, static_cast<unsigned char>(160 + 80 * f),
                        static_cast<unsigned char>(50 + 60 * f),
                        static_cast<unsigned char>(90 + 140 * f)};
        const double d = glm::length(b.pos - dyn.pos);
        const double r = clampd(d * 0.0014, 0.09, 2.6);
        glow_segment(b.prev, b.pos, r, hot, 3);
        DrawLine3D(to_rl(b.prev), to_rl(b.pos), Color{255, 244, 214, 255});
    }

    // --- Estelas y llama cohete de misiles --------------------------------
    for (const Missile& m : weapons.missiles) {
        const double v = glm::length(m.vel);
        if (v <= 1.0) continue;
        const Vec3 d = m.vel / v;

        // Humo fino basado en edad REAL y con desvanecimiento cerca de la camara
        // (evita que la estela vieja atraviese el objetivo de la camara trasera)
        const Vec3 eye_ned = from_rl(cam.cam.position);
        const std::size_t n = m.trail.size();
        for (std::size_t i = 0; i + 1 < n; ++i) {
            const double seg_len = glm::length(m.trail[i + 1].pos - m.trail[i].pos);
            if (seg_len < 0.5) continue;
            const double age0 = clampd((m.t - m.trail[i].birth_t) / 6.0, 0.0, 1.0);
            const double age1 = clampd((m.t - m.trail[i + 1].birth_t) / 6.0, 0.0, 1.0);
            if (age0 >= 0.99 && age1 >= 0.99) continue;
            const Vec3 mid = (m.trail[i].pos + m.trail[i + 1].pos) * 0.5;
            const double cam_d = glm::length(mid - eye_ned);
            const double cam_fade = clampd((cam_d - 10.0) / 18.0, 0.0, 1.0);
            if (cam_fade <= 0.02) continue;
            const float r0 = static_cast<float>(0.14 + 0.68 * age0);
            const float r1 = static_cast<float>(0.14 + 0.68 * age1);
            const unsigned char a =
                static_cast<unsigned char>(clampd(92.0 * (1.0 - 0.5 * (age0 + age1)) * cam_fade, 0, 100));
            const Vector3 p0 = to_rl(m.trail[i].pos), p1 = to_rl(m.trail[i + 1].pos);
            DrawCylinderEx(p0, p1, r0, r1, 6, Color{226, 232, 240, a});
            DrawCylinderEx(p0, p1, r0 * 1.85f, r1 * 1.85f, 6,
                           Color{202, 208, 218, static_cast<unsigned char>(a / 3)});
        }
        const Vec3 nozzle = m.pos - d * 1.95;
        if (!m.trail.empty()) {
            const double tail_gap = glm::length(nozzle - m.trail.back().pos);
            if (tail_gap > 0.6 && tail_gap < 60.0) {
                DrawCylinderEx(to_rl(m.trail.back().pos), to_rl(nozzle),
                               0.16f, 0.11f, 6, Color{236, 240, 248, 115});
            }
        }

        // Llama cohete con rampa suave tras la separacion (nunca atraviesa el avion)
        if (m.t > Missile::IGNITE_DELAY && m.t < Missile::IGNITE_DELAY + Missile::BURN) {
            const double ramp = clampd((m.t - Missile::IGNITE_DELAY) / 0.12, 0.0, 1.0);
            const double dist = glm::length(m.pos - dyn.pos);
            const double dist_scale = clampd(1.0 + dist * 0.0018, 1.0, 3.2);
            const double flame_len = 7.2 * ramp;
            const double core_len = 3.2 * ramp;
            if (flame_len > 0.3) {
                glow_segment(nozzle, nozzle - d * flame_len, 0.24 * ramp * dist_scale,
                             Color{255, 148, 42, 240}, 3);
                glow_segment(nozzle, nozzle - d * core_len, 0.14 * ramp * dist_scale,
                             Color{255, 244, 214, 255}, 2);
            }
        } else if (m.t > 0.35) {
            // Destello sutil a distancia durante el planeo para no perderlo de vista
            const double dist = glm::length(m.pos - dyn.pos);
            if (dist > 120.0) {
                glow_segment(m.pos - d * 1.6, m.pos + d * 1.4,
                             clampd(dist * 0.0009, 0.18, 1.8),
                             Color{255, 195, 110, 150}, 2, 0.55);
            }
        }
    }

    // --- Misiles antiaereos SAM entrantes ---------------------------------
    for (const SamMissile& sm : weapons.sam_missiles) {
        const double v = glm::length(sm.vel);
        if (v <= 1.0) continue;
        const Vec3 d = sm.vel / v;
        const std::size_t n = sm.trail.size();
        for (std::size_t i = 0; i + 1 < n; ++i) {
            if (glm::length(sm.trail[i + 1].pos - sm.trail[i].pos) < 0.5) continue;
            const double age = clampd((sm.t - sm.trail[i].birth_t) / 6.0, 0.0, 1.0);
            const unsigned char a = static_cast<unsigned char>(clampd(120.0 * (1.0 - age), 6, 130));
            const float r = static_cast<float>(0.22 + 0.95 * age);
            DrawCylinderEx(to_rl(sm.trail[i].pos), to_rl(sm.trail[i + 1].pos),
                           r, r * 0.9f, 5, Color{238, 214, 198, a});
        }
        const double dist = glm::length(sm.pos - dyn.pos);
        const double ds = clampd(1.0 + dist * 0.0022, 1.0, 3.6);
        glow_segment(sm.pos - d * 1.5, sm.pos - d * 8.5, 0.32 * ds,
                     Color{255, 72, 28, 245}, 3);
        glow_segment(sm.pos - d * 1.5, sm.pos - d * 4.0, 0.16 * ds,
                     Color{255, 242, 200, 255}, 2);
    }

    // --- Bengalas (contramedidas anti-SAM) --------------------------------
    for (const Flare& f : weapons.flares) {
        const double fade = clampd(1.0 - f.t / Flare::LIFE, 0.0, 1.0);
        const Vector3 p = to_rl(f.pos);
        BeginBlendMode(BLEND_ADDITIVE);
        DrawSphereEx(p, static_cast<float>(0.85 * fade + 0.25), 6, 8,
                     Color{255, 246, 200, static_cast<unsigned char>(255 * fade)});
        DrawSphereEx(p, static_cast<float>(2.4 * fade + 0.5), 6, 8,
                     Color{255, 165, 45, static_cast<unsigned char>(135 * fade)});
        EndBlendMode();
    }

    // --- Estelas y escapes de Bandidos ------------------------------------
    for (const Bandit& bd : weapons.bandits) {
        if (!bd.alive) continue;
        const double v = glm::length(bd.vel);
        if (v < 1.0) continue;
        const Vec3 fwd = bd.vel / v;
        glow_segment(bd.pos - fwd * 8.6, bd.pos - fwd * 14.5, 0.45, Color{255, 115, 36, 230}, 3);
        const std::size_t tn = bd.trail.size();
        for (std::size_t i = 0; i + 1 < tn; ++i) {
            const double frac = static_cast<double>(i) / std::max<std::size_t>(tn, 1);
            const unsigned char a = static_cast<unsigned char>(clampd(115.0 * frac, 4, 120));
            DrawLine3D(to_rl(bd.trail[i]), to_rl(bd.trail[i + 1]), Color{236, 240, 248, a});
        }
    }

    // --- Explosiones volumetricas (shader blackbody FBM + onda expansiva) --
    if (!weapons.blasts.empty() && !blast_gfx_ready_) {
        blast_shader_ = pw::assets::loadShader("explosion");
        loc_blast_view_ = GetShaderLocation(blast_shader_, "viewPos");
        loc_blast_time_ = GetShaderLocation(blast_shader_, "time");
        loc_blast_prog_ = GetShaderLocation(blast_shader_, "progress");
        blast_sphere_ = LoadModelFromMesh(GenMeshSphere(1.0f, 16, 20));
        blast_sphere_.materials[0].shader = blast_shader_;
        blast_gfx_ready_ = true;
    }
    for (const Blast& x : weapons.blasts) {
        const double r = x.radius();
        const double f = x.fade();
        const float prog = static_cast<float>(clampd(x.t / std::max(x.life, 0.01), 0.0, 1.0));
        const Vector3 c = to_rl(x.pos);

        if (blast_gfx_ready_ && blast_shader_.id != 0) {
            const float vp[3] = {cam.cam.position.x, cam.cam.position.y, cam.cam.position.z};
            const float tm = static_cast<float>(dyn.t + x.t * 1.4);
            SetShaderValue(blast_shader_, loc_blast_view_, vp, SHADER_UNIFORM_VEC3);
            SetShaderValue(blast_shader_, loc_blast_time_, &tm, SHADER_UNIFORM_FLOAT);
            SetShaderValue(blast_shader_, loc_blast_prog_, &prog, SHADER_UNIFORM_FLOAT);
            const Matrix xf = MatrixMultiply(
                MatrixScale(static_cast<float>(r), static_cast<float>(r), static_cast<float>(r)),
                MatrixTranslate(c.x, c.y + static_cast<float>(prog * r * 0.45), c.z));
            BeginBlendMode(BLEND_ALPHA);
            DrawMesh(blast_sphere_.meshes[0], blast_sphere_.materials[0], xf);
            EndBlendMode();
        }

        // Destello inicial + anillo de onda expansiva supersonica
        if (prog < 0.45f) {
            const float sf = 1.0f - prog / 0.45f;
            const float shock_r = static_cast<float>(r * (1.2 + 2.8 * prog));
            BeginBlendMode(BLEND_ADDITIVE);
            DrawSphereEx(c, static_cast<float>(r * 0.55 * sf), 6, 8,
                         Color{255, 248, 220, static_cast<unsigned char>(210 * sf)});
            DrawCircle3D(c, shock_r, Vector3{1.0f, 0.0f, 0.0f}, 90.0f,
                         Color{255, 220, 165, static_cast<unsigned char>(170 * sf)});
            EndBlendMode();
        }
    }
    rlEnableDepthMask();
}

void Simulator::draw_scene(Rectangle view) {
    // El plano lejano tiene que cubrir la malla entera y algo mas, o el
    // terreno se recortaria justo donde se disuelve en la bruma.
    cam.far_plane = std::max(12000.0, terrain_mesh.view_distance() * 1.25);
    // El suelo tiene que saber si hay nubes tapando el sol, o quedaria
    // iluminado a pleno mediodia bajo un cielo de tormenta.
    terrain_mesh.overcast = env.cloud_cover;
    cam.begin_3d();
    draw_horizon();
    terrain_mesh.draw(dyn.pos, tod, &cam.cam);
    draw_carrier();
    airfields.draw(dyn.pos, tod, terrain_mesh.view_distance());

    if (show_trail && trail_.size() > 1) {
        // La traza se apaga hacia el pasado: el presente es el mas brillante
        const std::size_t n = trail_.size();
        for (std::size_t i = 0; i + 1 < n; ++i) {
            const double f = static_cast<double>(i) / n;
            const Color c{0, static_cast<unsigned char>(30 + 150 * f),
                          static_cast<unsigned char>(20 + 90 * f), 255};
            DrawLine3D(to_rl(trail_[i]), to_rl(trail_[i + 1]), c);
        }
    }
    if (show_wind_field) draw_wind_field();
    if (flight_fx && vortices_.size() > 1) {
        rlDisableDepthMask();
        for (std::size_t i = 0; i + 1 < vortices_.size(); ++i) {
            // Solo unir segmentos continuos (evita saltos tras pausas de G)
            if (glm::length(vortices_[i + 1].L - vortices_[i].L) > 25.0) continue;
            const double s = 0.5 * (vortices_[i].strength + vortices_[i + 1].strength);
            const unsigned char a = static_cast<unsigned char>(clampd(s * 175.0, 0.0, 175.0));
            const Color vc{235, 242, 250, a};
            DrawLine3D(to_rl(vortices_[i].L), to_rl(vortices_[i + 1].L), vc);
            DrawLine3D(to_rl(vortices_[i].R), to_rl(vortices_[i + 1].R), vc);
        }
        rlEnableDepthMask();
    }
    // El agua es translucida: se compone sobre carrier y pistas.
    terrain_mesh.draw_water(dyn.pos, tod);

    // Pose actual del Su-57 para el modelo 3D articulado y la cabina
    Su57Pose pose{};
    pose.pos_ned     = dyn.pos;
    pose.quat        = dyn.quat;
    pose.elevator    = fbw.elevator;
    pose.aileron     = fbw.aileron;
    pose.rudder      = fbw.rudder;
    pose.flaps       = controls.flaps;
    pose.alpha       = dyn.tel.alpha;
    pose.tvc_pitch   = tvc.pitch;
    pose.tvc_yaw     = tvc.yaw;
    pose.throttle    = controls.throttle;
    pose.afterburner = dyn.tel.ab;
    pose.gear        = controls.gear;
    pose.steer       = dyn.steer;
    pose.stick_pitch = controls.pitch;
    pose.stick_roll  = controls.roll;
    pose.tint        = dyn.crashed ? 0.40 : 1.0;
    pose.time        = dyn.t;
    pose.mach              = dyn.tel.mach;
    pose.altitude          = dyn.tel.altitude;
    pose.cas_kmh           = dyn.tel.cas * 3.6;
    pose.pitch_rad         = dyn.tel.pitch;
    pose.roll_rad          = dyn.tel.roll;
    pose.heading_deg       = std::fmod(dyn.tel.yaw * R2D + 360.0, 360.0);
    pose.nz                = dyn.tel.nz;
    pose.fuel_frac         = dyn.fuel / std::max(CFG.fuel_capacity, 1.0);
    pose.missiles_left     = weapons.missiles_left;
    pose.gun_rounds        = weapons.rounds;
    pose.ambient_occlusion = terrain_mesh.ambient_occlusion;
    pose.ibl_reflections   = ibl_reflections;
    pose.flight_fx         = flight_fx;

    const bool use_solid = !show_wireframe && model_su57.ensure_loaded();

    // En cabina no se dibuja el exterior: se dibuja la cabina 3D al final
    const bool in_cockpit = (cam.mode == FlightCamera::COCKPIT);
    if (!in_cockpit) {
        if (use_solid) {
            const float vd = static_cast<float>(terrain_mesh.view_distance());
            model_su57.draw_exterior(pose, cam.cam, tod, vd * 0.45f, vd * 1.15f);
        } else {
            draw_wire_mesh(mesh_air, dyn.pos, dyn.quat, pose.tint);
            if (controls.gear > 0.4)
                draw_wire_mesh(mesh_gear, dyn.pos, dyn.quat, pose.tint);
        }
        if (show_forces) draw_forces();
    }
    // Armas y trazadoras DESPUES del caza (sin taparlo ni parpadear por z-buffer)
    draw_weapons();
    // Lineas de flujo de aire a alta velocidad (sensacion visceral de Mach 0.6 - 2.0)
    if (flight_fx && dyn.tel.tas > 140.0) {
        const double spd_k = clampd((dyn.tel.tas - 140.0) / 380.0, 0.0, 1.0);
        const Vec3 vdir = dyn.tel.v_ned / std::max(glm::length(dyn.tel.v_ned), 1.0);
        const Vec3 eye_ned = from_rl(cam.cam.position);
        const double streak_len = 8.0 + 28.0 * spd_k;
        const unsigned char sa = static_cast<unsigned char>(clampd(42.0 + 86.0 * spd_k, 0, 135));
        const Color sc{215, 232, 248, sa};
        rlDisableDepthMask();
        for (int i = 0; i < 40; ++i) {
            const double hx = std::fmod(i * 37.3 + 11.1, 140.0) - 70.0;
            const double hy = std::fmod(i * 61.7 + 29.3, 140.0) - 70.0;
            const double hz = std::fmod(i * 89.1 + 17.7, 100.0) - 50.0;
            Vec3 p{
                std::floor((eye_ned.x + hx) / 140.0) * 140.0 - hx + 70.0,
                std::floor((eye_ned.y + hy) / 140.0) * 140.0 - hy + 70.0,
                std::floor((eye_ned.z + hz) / 100.0) * 100.0 - hz + 50.0
            };
            if (glm::length(p - eye_ned) < 9.0) continue;
            DrawLine3D(to_rl(p), to_rl(p - vdir * streak_len), sc);
        }
        rlEnableDepthMask();
    }
    // Lo ultimo del mundo 3D: nubes y lluvia son translucidas y tienen que
    // componerse sobre todo lo demas ya dibujado.
    fx.draw_world(env, dyn.pos, dyn.tel.v_ned, tod);
    // Cabina 3D sobre el mundo exterior con profundidad limpia (sin que lluvia ni
    // nubes se cuelen dentro del habitaculo).
    if (in_cockpit && use_solid) {
        model_su57.draw_cockpit(pose, cam, tod);
    }
    cam.end_3d();
}

// Vineteo optico sutil en los bordes (sin lineas CRT oscuras que enturbian el 3D).
static Texture2D make_crt(int w, int h) {
    constexpr int RINGS = 28;
    constexpr double VIG_A = 32.0;   // oscurecimiento suave solo en esquinas
    const int band = std::max(1, static_cast<int>(std::min(w, h) * 0.18 / RINGS));
    Image img = GenImageColor(w, h, BLANK);
    auto* px = static_cast<unsigned char*>(img.data);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const int d = std::min(std::min(x, w - 1 - x), std::min(y, h - 1 - y));
            const int ring = d / band;
            int a = 0;
            if (ring < RINGS && 2 * ring * band < std::min(w, h))
                a = static_cast<int>(VIG_A * std::pow(1.0 - ring / 28.0, 2.4));
            unsigned char* p = px + 4 * (static_cast<std::size_t>(y) * w + x);
            p[0] = p[1] = p[2] = 0;
            p[3] = static_cast<unsigned char>(a);
        }
    }
    Texture2D tex = LoadTextureFromImage(img);
    UnloadImage(img);
    return tex;
}

// Pie de teletipo: FPS, fisica, tiempo de vuelo, escala, clima y masa, en la
// franja baja de la vista. Es lo primero que se mira al pausar o al cambiar la
// escala de tiempo, por eso va siempre visible. Ahora es una hairline con
// texto tenue, no una barra opaca: informa sin competir con el HUD.
void Simulator::draw_status_bar(Rectangle view, int screen_h) {
    const float y = static_cast<float>(screen_h) - 24.0f;
    DrawRectangle(static_cast<int>(view.x), static_cast<int>(y),
                  static_cast<int>(view.width), 24,
                  theme::with_alpha(theme::VOID_, 150));
    ui::hline(view.x, view.x + view.width, y, theme::HAIRLINE);
    struct Bit { std::string text; Color col; };
    std::vector<Bit> bits = {
        {TextFormat("%d FPS", GetFPS()), theme::STEEL_DIM},
        {TextFormat("FISICA %.0f HZ", PHYS_HZ), theme::STEEL_DIM},
        {TextFormat("T+%07.1f S", dyn.tel.t), theme::PHOS_MID},
        {TextFormat("ESCALA x%g", time_scale),
         time_scale < 1.0 ? theme::AMBER : theme::STEEL_DIM},
        {env.weather_name(), theme::CYAN_DIM},
        {TextFormat("MASA %.0f KG", dyn.tel.mass), theme::STEEL_DIM},
    };
    if (paused) bits.push_back({"== PAUSA ==", theme::AMBER});
    float x = view.x + 18.0f;
    for (const Bit& b : bits) {
        ui::text(x, y + 7.0f, b.text.c_str(), 9.0f, b.col, 1.0f);
        x += ui::width(b.text.c_str(), 9.0f, 1.0f) + 14.0f;
        ui::vline(x, y + 7.0f, y + 17.0f, theme::HAIRLINE);
        x += 14.0f;
    }
}

// Banner de perdida: con el avion caido, la escena muestra la causa y como
// volver a empezar. Sin el, el piloto no sabe si el simulador se ha colgado.
void Simulator::draw_crash_banner(Rectangle view) {
    const char* title = "PERDIDA DEL JET";
    std::string sub = dyn.tel.crash_reason;
    for (char& c : sub) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    const float cx = view.x + view.width * 0.5f;
    const float cy = view.y + view.height * 0.5f;
    const float tw = ui::width(title, 30.0f, 3.0f, ui::Weight::SemiBold);
    const float sw = ui::width(sub.c_str(), 11.0f, 1.4f);
    const float bw = std::max(tw, sw) + 80.0f;
    const Rectangle box{cx - bw * 0.5f, cy - 52.0f, bw, 104.0f};
    ui::glass(box, 0.90f, 6.0f);
    ui::outline(box, theme::with_alpha(theme::RED_, 150), 6.0f);
    DrawRectangle(static_cast<int>(box.x) + 14,
                  static_cast<int>(box.y) + 14, 2,
                  static_cast<int>(box.height) - 28, theme::RED_);
    ui::text_center(cx, cy - 36.0f, title, 30.0f, theme::RED_, 3.0f,
                    ui::Weight::SemiBold);
    ui::text_center(cx, cy + 4.0f, sub.c_str(), 11.0f, theme::BONE, 1.4f);
    ui::text_center(cx, cy + 26.0f, "[R] REINICIAR", 9.0f, theme::PHOS_MID,
                    1.6f, ui::Weight::SemiBold);
}

void Simulator::draw(int screen_w, int screen_h) {
    const Rectangle view = hud.view_rect(true, screen_w, screen_h);

    // El mundo: cielo, astros, escena 3D y relampago, en ese orden. Sol, luna
    // y estrellas van entre el degradado y el terreno, asi el terreno los
    // tapa al ponerse por delante sin compararlos en profundidad con nada. El
    // relampago va antes del HUD: ilumina el mundo, no los instrumentos.
    auto draw_world = [&] {
        // Actualizar las 3 pantallas MFD vivas ANTES de entrar en BeginMode3D
        if (cam.mode == FlightCamera::COCKPIT && !show_wireframe && model_su57.ensure_loaded()) {
            Su57Pose mp{};
            mp.throttle      = controls.throttle;
            mp.afterburner   = dyn.tel.ab;
            mp.gear          = controls.gear;
            mp.time          = dyn.t;
            mp.mach          = dyn.tel.mach;
            mp.altitude      = dyn.tel.altitude;
            mp.cas_kmh       = dyn.tel.cas * 3.6;
            mp.pitch_rad     = dyn.tel.pitch;
            mp.roll_rad      = dyn.tel.roll;
            mp.heading_deg   = std::fmod(dyn.tel.yaw * R2D + 360.0, 360.0);
            mp.nz            = dyn.tel.nz;
            mp.fuel_frac     = dyn.fuel / std::max(CFG.fuel_capacity, 1.0);
            mp.missiles_left = weapons.missiles_left;
            mp.gun_rounds    = weapons.rounds;
            model_su57.update_mfds(mp);
        }
        draw_sky_dome(tod, cam, dyn.tel.altitude, env.cloud_cover, dyn.t);
        draw_celestial(tod, cam.cam, dyn.tel.altitude, view);
        draw_scene(view);
        fx.draw_screen(env, view);
    };

    // --- Desenfoque por G ------------------------------------------------
    // Bajo G la vision no se apaga de golpe: primero se emborrona. Cae la
    // presion de perfusion en la retina y los conos de la periferia dejan de
    // resolver detalle antes de quedarse sin luz; de ahi que un piloto hable
    // de "velo gris" y no de que se hiciera de noche.
    //
    // Para emborronar hay que releer lo pintado, asi que SOLO en ese caso el
    // mundo se dibuja en una textura. En vuelo normal va directo a pantalla,
    // y no es un detalle: la textura no tiene antialiasing, en una Retina se
    // crea a la mitad de resolucion, y el primer intento la usaba siempre.
    // Ademas no se limpiaba: el color se repintaba entero con el cielo, pero
    // la PROFUNDIDAD de los fotogramas anteriores se quedaba, y todo lo que
    // alguna vez estuvo mas cerca tapaba lo nuevo como una figura invisible.
    // Asi desaparecia el avion. Emborronando, la resolucion da igual.
    const double g = clampd(std::max(dyn.tel.gloc, dyn.tel.redout), 0.0, 1.0);
    const double blur = clampd((g - 0.14) / 0.5, 0.0, 1.0);
    if (blur <= 0.01) {
        draw_world();
    } else {
        if (!scene_ready_ || scene_tex_.texture.width != screen_w
            || scene_tex_.texture.height != screen_h) {
            if (scene_ready_) UnloadRenderTexture(scene_tex_);
            scene_tex_ = LoadRenderTexture(screen_w, screen_h);
            scene_ready_ = true;
        }
        BeginTextureMode(scene_tex_);
        ClearBackground(theme::VOID_);      // color Y profundidad
        draw_world();
        EndTextureMode();

        // La textura sale con la Y invertida (OpenGL cuenta las filas de
        // abajo arriba); la altura negativa le dice a raylib que la voltee.
        const Rectangle src{0.0f, 0.0f, static_cast<float>(screen_w),
                            -static_cast<float>(screen_h)};
        DrawTextureRec(scene_tex_.texture, src, Vector2{0.0f, 0.0f}, WHITE);
        // La misma imagen repetida con desplazamientos pequenos: un
        // desenfoque de caja pobre, pero que se comporta como el bueno.
        const float amp = static_cast<float>(blur * 10.0);
        static const float DX[6] = {1.0f, -1.0f, 0.0f, 0.0f, 0.7f, -0.7f};
        static const float DY[6] = {0.0f, 0.0f, 1.0f, -1.0f, 0.7f, -0.7f};
        const unsigned char a =
            static_cast<unsigned char>(clampd(78.0 * blur, 0, 255));
        for (int i = 0; i < 6; ++i)
            DrawTextureRec(scene_tex_.texture, src,
                           Vector2{DX[i] * amp, DY[i] * amp},
                           Color{255, 255, 255, a});
    }

    // Tubo de rayos catodicos sobre la escena y debajo de los instrumentos.
    const int vw = static_cast<int>(view.width);
    const int vh = static_cast<int>(view.height);
    if (vw > 0 && vh > 0 && (!crt_ready_ || crt_tex_.width != vw
                             || crt_tex_.height != vh)) {
        if (crt_ready_) UnloadTexture(crt_tex_);
        crt_tex_ = make_crt(vw, vh);
        crt_ready_ = true;
    }
    if (crt_ready_)
        DrawTexture(crt_tex_, static_cast<int>(view.x), static_cast<int>(view.y), WHITE);

    // Con el mapa abierto, el HUD se retira: el mapa es modal y dos capas de
    // instrumentos superpuestas no se leen. El mapa ya trae su propia cartela.
    if (!map.open) {
        // El radar ocupa la esquina que tapa el panel lateral, asi que se apaga
        // mientras el panel esta abierto: dibujarlo debajo era gastar pixeles
        // para manchar el cristal.
        if (show_radar && !hud.show_panel)
            radar.draw(view, dyn.tel, dyn.pos, env.terrain, contacts,
                       weapons.locked, weapons.lock_pos);
        hud.draw(*this, screen_w, screen_h);
    }
    // El mapa va por encima de TODO, incluido el HUD: mientras se consulta,
    // es lo unico que importa.
    map.draw(env.terrain, dyn.tel, dyn.pos, contacts, trail_,
             Rectangle{0.0f, 0.0f, static_cast<float>(screen_w),
                       static_cast<float>(screen_h)});
    draw_status_bar(view, screen_h);
    if (message_t > 0.0) {
        // Aviso del simulador, bajo el arco de rumbo: cristal y una hairline
        // de acento. Un bloque invertido de ancho completo tapaba el vuelo.
        const float cx = view.x + view.width * 0.5f;
        const float tw = ui::width(message.c_str(), 10.5f, 1.4f,
                                   ui::Weight::SemiBold);
        const Rectangle r{cx - tw * 0.5f - 18.0f, 62.0f, tw + 36.0f, 24.0f};
        ui::glass(r, 0.72f, 3.0f);
        ui::outline(r, theme::with_alpha(theme::PHOS_DIM, 160), 3.0f);
        ui::text_center(cx, 69.0f, message.c_str(), 10.5f, theme::PHOS_MID,
                        1.4f, ui::Weight::SemiBold);
    }
    if (dyn.tel.crashed) draw_crash_banner(view);
}

}  // namespace su57
