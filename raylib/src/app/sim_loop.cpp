#include "app/sim_loop.hpp"

#include <raymath.h>
#include <rlgl.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>

#include "net/net.hpp"
#include "view/pw/pw_assets.hpp"
#include "view/theme.hpp"
#include "view/ui.hpp"

namespace su57 {

Simulator::Simulator()
    : dyn(env), peer_dyn_(env), terrain_mesh(env.terrain), airfields(env.terrain),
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
    // Las baterias SAM NO se copian aqui: el radar y el mapa ya dibujan las
    // vivas desde `weapons.sams`, y duplicarlas dejaba dos marcas por bateria
    // ademas de dejar marcas fantasma en un duelo, donde no hay SAM.
}

void Simulator::rebuild_world(std::uint32_t seed, int preset) {
    net.set_world(seed, preset);
    if (env.terrain.seed() == seed && env.terrain.preset() == preset) return;
    const bool was_ready = env.terrain.ready();
    env.terrain.reseed(seed, preset);
    if (!was_ready) return;
    terrain_mesh.reset();
    airfields.reset();
    map.unload();
    prepare_contacts();
    notify(TextFormat("MUNDO REGENERADO: %s #%u", world_preset_name(preset), seed));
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
    // Siempre se aparece en primera persona (cabina), venga de donde venga.
    cam.mode = FlightCamera::COCKPIT;
    cam.center_look();
    fbw.reset();
    tvc.reset();
    trail_.clear();
    vortices_.clear();
    crash_sounded_ = false;
    death_t_ = 0.0;
    weapons.hull = 100.0;
    weapons.pending_damage = 0.0;
    weapons.hit_flash = 0.0;
    weapons.damage_cause.clear();
    prev_rwr_track_ = false;
    prev_locked_ = false;
    prev_flaps_ = on_runway;
    prev_eng_fail_[0] = prev_eng_fail_[1] = false;
    dmg_voice_stage_ = 0;
    out_ammo_said_ = false;
    out_msl_said_ = false;
    // Reintentar: la mision en curso vuelve a empezar con el marcador y la
    // municion de antes. Solo si el mundo existe (el constructor llama aqui
    // antes de generar el relieve).
    if (!contacts.empty()) {
        weapons.score = weapons.mission.score_start;
        weapons.reload();
        weapons.start_mission(weapons.mission.number, dyn.pos, env.terrain);
    }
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
    // Reiniciar (tecla R o reintentar) en mitad de un duelo no debe devolver
    // la IA ni apilar a los dos aviones en el mismo punto.
    if (net_mode) {
        net_strip_ai();
        net_place_squad();
    }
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
                if (weapons.missiles_left < m_antes) {
                    sound.missile_launch();
                    cam.add_hit_shake(0.28);
                }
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
                    if (weapons.flares_left < f_antes) { sound.flare(); sound.voice_info("chaff"); }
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
            if (weapons.flares_left < f_antes) { sound.flare(); sound.voice_info("chaff"); }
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
    // Parte de mision: ENTER pasa a la siguiente. La fisica esta parada
    // mientras se lee, asi que el avion sigue en cubierta, rearmado.
    if (weapons.mission.phase == MissionPhase::DEBRIEF && debrief_t_ > 0.6
        && (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER)
            || IsGamepadButtonPressed(0, GAMEPAD_BUTTON_RIGHT_FACE_DOWN))) {
        dyn.fuel = CFG.fuel_capacity;
        weapons.reload();
        weapons.start_mission(weapons.mission.number + 1, dyn.pos, env.terrain);
        notify("NUEVA MISION");
    }
    // Comandos de radio al ala: 5 formacion, 6 atacar mi blanco, 7 cubrirme,
    // 8 regresar a base. Las teclas 1-4 ya cambian la pagina del panel.
    if (IsKeyPressed(KEY_FIVE)) weapons.command_wingman(WingCmd::FORMATION);
    if (IsKeyPressed(KEY_SIX)) weapons.command_wingman(WingCmd::ATTACK);
    if (IsKeyPressed(KEY_SEVEN)) weapons.command_wingman(WingCmd::COVER);
    if (IsKeyPressed(KEY_EIGHT)) weapons.command_wingman(WingCmd::RTB);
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
        if (weapons.missiles_left < antes) {
            sound.missile_launch();
            cam.add_hit_shake(0.28);
        }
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

    // FOV con +/- . La rueda YA NO hace zoom: se ajusta en AJUSTES (FOV y
    // posicion de cabina) y asi no se mueve sin querer con el trackpad.
    if (IsKeyDown(KEY_EQUAL) || IsKeyDown(KEY_KP_ADD)) cam.zoom_fov(-0.6);
    if (IsKeyDown(KEY_MINUS) || IsKeyDown(KEY_KP_SUBTRACT)) cam.zoom_fov(0.6);
    const float wheel = GetMouseWheelMove();
    if (wheel != 0.0f) {
        // Con el mapa abierto, la rueda es del mapa: es lo que el usuario
        // esta mirando, y cambiar el campo de vision detras no se veria.
        // Con el panel lateral delante, la rueda lo recorre (lo hace el HUD).
        if (map.open) map.zoom(wheel);
        else if (hud.show_panel) { /* el HUD la consume */ }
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
    const int hits_antes = weapons.shots_hit;
    weapons.update(h, env.terrain, &dyn);
    if (weapons.kill_event) sound.kill_chime();
    if (weapons.radio_beep_event) sound.radio_beep();
    if (weapons.shots_hit > hits_antes) sound.hit_confirm();
    if (weapons.bullet_hit_player) sound.airframe_hit();
    for (int i = 0; i < weapons.missile_near_miss; ++i) sound.missile_pass();

    // --- Integracion completa de voz Rita (combate, amenazas direccionales y sistemas) ---
    if (!dyn.crashed) {
        // 1. Misil entrante con direccion y elevacion relativas al avion
        if (weapons.rwr_launch) {
            const SamMissile* closest = nullptr;
            double best_d = 1e12;
            for (const SamMissile& sm : weapons.sam_missiles) {
                if (!sm.alive || sm.decoyed) continue;
                const bool for_me = weapons.passive ? sm.at_peer : !sm.at_peer;
                if (!for_me) continue;
                const double d = glm::length(sm.pos - dyn.pos);
                if (d < best_d) { best_d = d; closest = &sm; }
            }
            if (closest != nullptr && best_d < 16000.0) {
                const Vec3 loc = dcm_mul(quat_to_dcm(dyn.quat), closest->pos - dyn.pos);
                int dir = 0;
                if (std::fabs(loc.y) > std::fabs(loc.x) * 0.45)
                    dir = (loc.y > 0.0) ? 1 : -1;
                else
                    dir = (loc.x >= 0.0) ? 2 : -2;
                int elev = 0;
                if (loc.z < -best_d * 0.22) elev = 1;
                else if (loc.z > best_d * 0.22) elev = -1;
                sound.threat_warning(closest->from_air ? "missile" : "sam_attack",
                                     dir, elev, true);
            } else {
                sound.voice_critical("rwr_launch");
            }
        } else if (weapons.rwr_tracking && !prev_rwr_track_) {
            sound.voice_caution("rwr_lock");
        }
        prev_rwr_track_ = weapons.rwr_tracking;

        // 2. Enganche de blanco propio / autorizacion de lanzamiento
        if (weapons.locked && !prev_locked_) {
            if (weapons.missiles_left > 0 && weapons.lock_range < 18000.0)
                sound.voice_info("launch_authorized");
            else
                sound.voice_info("target_locked");
        }
        prev_locked_ = weapons.locked;

        // 3. Agotamiento de municion / misiles
        if (weapons.missiles_left <= 0 && !out_msl_said_) {
            sound.voice_caution("out_of_missiles");
            out_msl_said_ = true;
        } else if (weapons.missiles_left > 0) {
            out_msl_said_ = false;
        }
        if (weapons.rounds <= 0 && !out_ammo_said_) {
            sound.voice_caution("out_of_ammo");
            out_ammo_said_ = true;
        } else if (weapons.rounds > 0) {
            out_ammo_said_ = false;
        }

        // 4. Sistemas de a bordo: flaps, cizalladura, fallo de motor y danos
        const bool flaps_now = controls.flaps > 0.5;
        if (flaps_now != prev_flaps_) sound.voice_info("flaps");
        prev_flaps_ = flaps_now;

        if (env.storm > 0.65 && !dyn.tel.on_ground)
            sound.voice_caution("windshear");

        if (dyn.prop.failed[0] && !prev_eng_fail_[0]) sound.voice_critical("engine_left_fail");
        if (dyn.prop.failed[1] && !prev_eng_fail_[1]) sound.voice_critical("engine_right_fail");
        prev_eng_fail_[0] = dyn.prop.failed[0];
        prev_eng_fail_[1] = dyn.prop.failed[1];

        if (weapons.hull > 75.0) {
            dmg_voice_stage_ = 0;
        } else if (weapons.hull <= 25.0 && dmg_voice_stage_ < 3) {
            dmg_voice_stage_ = 3;
            sound.voice_critical("fire");
        } else if (weapons.hull <= 45.0 && dmg_voice_stage_ < 2) {
            dmg_voice_stage_ = 2;
            sound.warning("generator");
        } else if (weapons.hull <= 65.0 && dmg_voice_stage_ < 1) {
            dmg_voice_stage_ = 1;
            sound.voice_caution("hydraulic");
        }
    }
    // Cada explosion nueva suena una vez, con fuerza y brillo segun la
    // distancia: lejos es un trueno grave, cerca es un golpe seco + onda de choque.
    for (const Blast& b : weapons.new_blasts) {
        const double d = glm::length(b.pos - dyn.pos);
        const double atten = clampd(1.0 - d / 7000.0, 0.18, 1.0);
        sound.explosion(clampd(b.power * 0.8 * atten + 0.1, 0.18, 1.0), d);
        if (d < 550.0 && b.power > 0.35) {
            const double shock = clampd((1.0 - d / 550.0) * b.power * 0.95, 0.12, 1.15);
            cam.add_hit_shake(shock);
        }
    }
    // Vibracion tactil al disparar el canon GSh-30-1 de 30 mm.
    if (weapons.firing) cam.add_hit_shake(0.11);

    // Integridad del casco: el dano llega acumulado desde las armas.
    if (weapons.pending_damage > 0.0 && !dyn.crashed) {
        const double dmg = weapons.pending_damage;
        const double heavy = std::max(weapons.player_hit_heavy, dmg);
        weapons.hull -= dmg;
        weapons.pending_damage = 0.0;
        weapons.player_hit_heavy = 0.0;

        // Sacudida proporcional al calibre: una bala da un golpe seco; un misil
        // sacude toda la celula e imprime un impulso angular real en 6-DOF.
        const bool is_missile = (heavy >= 20.0);
        cam.add_hit_shake(is_missile ? 1.45 : clampd(0.42 + dmg * 0.04, 0.42, 0.85));
        if (!dyn.tel.on_ground) {
            const Vec3 loc = dcm_mul(quat_to_dcm(dyn.quat), weapons.player_hit_from - dyn.pos);
            const double sy = (loc.y >= 0.0) ? -1.0 : 1.0;
            const double sz = (loc.z >= 0.0) ? -1.0 : 1.0;
            const double kick = is_missile ? 0.58 : clampd(0.08 + dmg * 0.012, 0.08, 0.22);
            dyn.omega.x += sy * kick;
            dyn.omega.y += sz * kick * 0.45;
        }
        if (weapons.hull > 0.0) sound.crash_light();
        if (weapons.hull <= 0.0) {
            weapons.hull = 0.0;
            dyn.crashed = true;
            dyn.crash_reason = weapons.damage_cause.empty()
                ? "Aeronave destruida" : weapons.damage_cause;
            dyn.tel.crashed = true;
            dyn.tel.crash_reason = dyn.crash_reason;
            sound.crash();
            crash_sounded_ = true;
            weapons.add_player_blast(dyn.pos);
        }
    }
    if (arcade_mode && !dyn.crashed && weapons.hit_flash < 0.05)
        weapons.hull = std::min(100.0, weapons.hull + 1.4 * h);
    if (weapons.hull < 45.0 && !dyn.crashed) {
        // Un caza herido humea: lo ve la camara externa y lo oye el piloto.
        smoke_acc_ += h;
        if (smoke_acc_ > 0.05) {
            smoke_acc_ = 0.0;
            const Mat3 C = quat_to_dcm(dyn.quat);
            const Vec3 at = dyn.pos + dcm_mul_T(C, Vec3{-5.0, 1.2, 0.0});
            weapons.fx.smoke_puff(at, dcm_mul_T(C, dyn.vel), 2.6, false);
            if (weapons.hull < 22.0) weapons.fx.smoke_puff(at, dcm_mul_T(C, dyn.vel), 2.0, true);
        }
    }

    // Mision: al volver a portaaviones O cualquier base aerea se abre el parte.
    // En CAPTURA DE BASE hace falta aterrizar (o pasada baja <220m en Arcade).
    double af_h = 0.0;
    const bool on_any_base = env.terrain.on_runway(dyn.pos.x, dyn.pos.y)
        || airfields.surface_at(dyn.pos.x, dyn.pos.y, af_h);
    if (weapons.mission.phase == MissionPhase::RTB && !dyn.crashed) {
        const bool landed = dyn.tel.on_ground && dyn.tel.tas < 18.0 && on_any_base;
        const bool is_cap = (weapons.mission.kind == MissionKind::AIRFIELD_CAPTURE);
        const bool low_pass_cap = is_cap && arcade_mode && weapons.mission.has_objective
            && glm::length(dyn.pos - weapons.mission.objective_pos) < 520.0
            && dyn.tel.agl < 220.0;
        if (landed || low_pass_cap) {
            if (is_cap) {
                weapons.score += 1000;
                weapons.push_feed(WeaponSystem::FeedEntry::KILL,
                                  "BASE AEREA CAPTURADA  +1000 PTS");
                notify("BASE AEREA CAPTURADA (+1000 PTS)");
            }
            weapons.mission.phase = MissionPhase::DEBRIEF;
            debrief_t_ = 0.0;
            sound.kill_chime();
        }
    }
    if (weapons.mission_event) {
        sound.kill_chime();
        if (weapons.mission.kind == MissionKind::AIRFIELD_CAPTURE)
            notify("DEFENSORES ABATIDOS - ATERRIZA PARA CAPTURAR LA BASE");
        else
            notify("OBJETIVO CUMPLIDO - ATERRIZA EN CUALQUIER BASE O PORTAAVIONES");
    }

    // Estampido sonico al romper Mach 1.0
    const bool supersonic = (dyn.tel.mach >= 1.0);
    if (supersonic && !was_supersonic_ && dyn.t > 1.5) {
        sound.sonic_boom();
        notify("BARRERA DEL SONIDO - MACH 1.0");
    }
    was_supersonic_ = supersonic;

    // Captura libre de bases enemigas al aterrizar en cualquier aeropuerto hostil
    // (o en pasada rasante <180 m en Arcade si no hay cazas enemigos encima).
    if (!dyn.crashed && !net_mode) {
        const bool landed_af = dyn.tel.on_ground && dyn.tel.tas < 22.0
            && airfields.surface_at(dyn.pos.x, dyn.pos.y, af_h);
        bool low_pass_af = false;
        if (arcade_mode && dyn.tel.agl < 180.0) {
            bool hostile_near = false;
            for (const Bandit& b : weapons.bandits)
                if (b.alive && !b.ally && !b.friendly
                    && glm::length(b.pos - dyn.pos) < 2800.0) { hostile_near = true; break; }
            low_pass_af = !hostile_near;
        }
        if (landed_af || low_pass_af) {
            const int cap_idx = airfields.capture_at(dyn.pos.x, dyn.pos.y, landed_af ? 1200.0 : 520.0);
            if (cap_idx >= 0) {
                const auto& afs = airfields.all();
                const char* bname = afs[static_cast<std::size_t>(cap_idx)].name;
                weapons.score += 1000;
                weapons.hull = 100.0;
                weapons.reload();
                dyn.fuel = CFG.fuel_capacity;
                sound.kill_chime();
                weapons.kill_banner = std::string("TERRITORIO CAPTURADO · ") + bname + "  +1000";
                weapons.kill_banner_t = 3.2;
                weapons.push_feed(WeaponSystem::FeedEntry::KILL,
                                  std::string("CONTROL: ") + bname + " CAPTURADA ("
                                  + std::to_string(airfields.captured_count()) + "/"
                                  + std::to_string(afs.size()) + ")");
                notify(TextFormat("BASE CAPTURADA: %s (+1000 PTS)", bname));
            }
        }
    }

    // Reabastecimiento, reparacion y rearmado automatico al aterrizar en base o portaaviones
    rearm_cd_ = std::max(0.0, rearm_cd_ - h);
    if (dyn.tel.on_ground && !dyn.crashed && dyn.tel.tas < 16.0 && rearm_cd_ <= 0.0
        && on_any_base) {
        const int max_m = arcade_mode ? WeaponSystem::MISSILE_COUNT_ARCADE : WeaponSystem::MISSILE_COUNT;
        const int max_r = arcade_mode ? WeaponSystem::GUN_ROUNDS_ARCADE : WeaponSystem::GUN_ROUNDS;
        if (dyn.fuel < CFG.fuel_capacity * 0.92 || weapons.missiles_left < max_m
            || weapons.rounds < max_r || weapons.hull < 99.0) {
            dyn.fuel = CFG.fuel_capacity;
            weapons.hull = 100.0;
            weapons.reload();
            rearm_cd_ = 12.0;
            sound.radio_beep();
            notify("REPARADO, REABASTECIDO Y REARMADO EN BASE");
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
    if (dyn.crashed) death_t_ += frame_dt; else death_t_ = 0.0;
    if (weapons.mission.phase == MissionPhase::DEBRIEF) debrief_t_ += frame_dt;
    const bool in_debrief = weapons.mission.phase == MissionPhase::DEBRIEF;
    if (!paused && !in_debrief) {
        const double dt = frame_dt * time_scale;
        physics(dt);
        message_t = std::max(0.0, message_t - frame_dt);
        // Traza de la trayectoria: un punto cada 0.12 s
        trail_acc_ += dt;
        if (show_trail && trail_acc_ > 0.12) {
            trail_acc_ = 0.0;
            trail_.push_back(dyn.pos);
            if (trail_.size() > 240) trail_.erase(trail_.begin());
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
    cam.set_shake(dyn.tel.nz, dyn.tel.qbar, dyn.tel.alpha);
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
    if (net_mode) net_tick(frame_dt);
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

// Portaaviones naval (360 m de eslora total, cubierta a 20 m): casco abocardado
// con obra viva roja, cubierta antideslizante por planchas con marcas de frenada,
// pista axial alineada con el despegue del Su-57, cables de frenado de acero,
// deflectores de chorro (JBD), ascensores, isla multinivel sombreada por el sol
// con puente acristalado, radar giratorio, torretas CIWS, OLS "meatball" y luces.
void Simulator::draw_carrier() {
    const double L = Terrain::CARRIER_LEN;          // 300 m hacia proa
    const double S = -60.0;                         // -60 m hacia popa
    const double W = Terrain::CARRIER_HALF_W;       // 38 m semiancho de cubierta
    const double z = -Terrain::CARRIER_DECK;        // -20 m (NED arriba = negativo)
    const double day = clampd(tod.daylight(), 0.0, 1.0);

    // Iluminacion direccional segun posicion del sol para dar volumen real 3D
    const double sun_ang = (tod.hour - 6.0) / 12.0 * M_PI;
    const Vec3 sun_dir = glm::normalize(Vec3{
        0.35, std::cos(sun_ang), -std::max(0.20, std::sin(sun_ang))
    });
    auto lit = [&](int r, int g, int b, const Vec3& normal, unsigned char a = 255) {
        const double ndl = std::max(0.0, glm::dot(glm::normalize(normal), sun_dir));
        const double amb = 0.24 + 0.30 * day;
        const double diff = 0.52 * day * ndl;
        const double k = clampd(amb + diff, 0.14, 1.15);
        return Color{static_cast<unsigned char>(clampd(r * k + 4, 0, 255)),
                     static_cast<unsigned char>(clampd(g * k + 5, 0, 255)),
                     static_cast<unsigned char>(clampd(b * k + 6, 0, 255)), a};
    };
    auto quad = [](const Vec3& c, const Vec3& u, const Vec3& v, Color col) {
        const Vec3 a = c - u - v, b = c + u - v, d = c + u + v, e = c - u + v;
        DrawTriangle3D(to_rl(a), to_rl(b), to_rl(d), col);
        DrawTriangle3D(to_rl(a), to_rl(d), to_rl(e), col);
        DrawTriangle3D(to_rl(a), to_rl(d), to_rl(b), col);
        DrawTriangle3D(to_rl(a), to_rl(e), to_rl(d), col);
    };
    auto quad4 = [](const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d, Color col) {
        DrawTriangle3D(to_rl(a), to_rl(b), to_rl(c), col);
        DrawTriangle3D(to_rl(a), to_rl(c), to_rl(d), col);
        DrawTriangle3D(to_rl(a), to_rl(c), to_rl(b), col);
        DrawTriangle3D(to_rl(a), to_rl(d), to_rl(c), col);
    };
    auto box = [&](const Vec3& c, double hx, double hy, double hz, int r, int g, int b) {
        quad(c + Vec3{0, 0, -hz}, Vec3{hx, 0, 0}, Vec3{0, hy, 0}, lit(r, g, b, {0, 0, -1}));
        quad(c + Vec3{0,  hy, 0}, Vec3{hx, 0, 0}, Vec3{0, 0, hz}, lit(r, g, b, {0, 1, 0}));
        quad(c + Vec3{0, -hy, 0}, Vec3{hx, 0, 0}, Vec3{0, 0, hz}, lit(r, g, b, {0, -1, 0}));
        quad(c + Vec3{ hx, 0, 0}, Vec3{0, hy, 0}, Vec3{0, 0, hz}, lit(r, g, b, {1, 0, 0}));
        quad(c + Vec3{-hx, 0, 0}, Vec3{0, hy, 0}, Vec3{0, 0, hz}, lit(r, g, b, {-1, 0, 0}));
    };

    const Vec3 N_UP{0, 0, -1};
    const Color deck_base = lit(52, 56, 62, N_UP);
    const Color deck_alt  = lit(47, 51, 57, N_UP);
    const Color deck_skid = lit(34, 37, 41, N_UP);
    const Color white_ln  = lit(222, 226, 220, N_UP);
    const Color yellow_ln = lit(228, 186, 44, N_UP);
    const Color red_ln    = lit(182, 46, 40, N_UP);
    const Color steel_dk  = lit(68, 74, 82, N_UP);
    const Color cable_col = lit(28, 30, 34, N_UP);

    // --- 1. Casco abocardado (estrecho en linea de flotacion, ancho en cubierta) ---
    const double z_mid = z + 5.5;           // borde inferior del voladizo de cubierta
    const double z_red = z + 16.4;          // linea superior de obra viva roja
    const double z_sea = z + 20.4;          // bajo nivel del mar
    const double W_hull = W - 11.0;         // 27 m semiancho de casco en flotacion
    const double W_bow  = W * 0.56;
    for (int s : {-1, 1}) {
        const Vec3 n_flare{0.0, s * 0.65, 0.76};
        const Vec3 n_side{0.0, static_cast<double>(s), 0.12};
        // Voladizo abocardado bajo la cubierta
        quad4({S, s * W, z}, {L, s * W, z}, {L - 10.0, s * W_hull, z_mid}, {S + 6.0, s * W_hull, z_mid},
              lit(58, 64, 72, n_flare));
        // Costado principal gris naval
        quad4({S + 6.0, s * W_hull, z_mid}, {L - 10.0, s * W_hull, z_mid},
              {L - 16.0, s * (W_hull - 1.5), z_red}, {S + 10.0, s * (W_hull - 1.5), z_red},
              lit(74, 80, 88, n_side));
        // Obra viva roja antifouling
        quad4({S + 10.0, s * (W_hull - 1.5), z_red}, {L - 16.0, s * (W_hull - 1.5), z_red},
              {L - 20.0, s * (W_hull - 2.5), z_sea}, {S + 14.0, s * (W_hull - 2.5), z_sea},
              lit(128, 38, 34, n_side));
        // Pasarela lateral (catwalk) + petril metalico en borde de cubierta
        box(Vec3{(S + L) * 0.5, s * (W + 1.3), z + 1.1}, (L - S) * 0.48, 1.3, 0.35, 62, 68, 76);
        box(Vec3{(S + L) * 0.5, s * (W + 2.5), z + 0.25}, (L - S) * 0.48, 0.18, 0.55, 86, 92, 100);
    }
    // Espejo de popa (transom) con hangar inferior
    quad4({S, -W, z}, {S, W, z}, {S + 6.0, W_hull, z_mid}, {S + 6.0, -W_hull, z_mid},
          lit(48, 52, 58, {-1, 0, 0.4}));
    quad4({S + 6.0, -W_hull, z_mid}, {S + 6.0, W_hull, z_mid},
          {S + 10.0, W_hull - 1.5, z_red}, {S + 10.0, -(W_hull - 1.5), z_red},
          lit(62, 68, 76, {-1, 0, 0}));
    quad4({S + 10.0, -(W_hull - 1.5), z_red}, {S + 10.0, W_hull - 1.5, z_red},
          {S + 14.0, W_hull - 2.5, z_sea}, {S + 14.0, -(W_hull - 2.5), z_sea},
          lit(120, 36, 32, {-1, 0, 0}));

    // Proa lanzada (ski-jump sutil y tajamar naval realista)
    {
        const double x0 = L, x1 = L + 34.0;
        const double z1 = z - 3.6;
        // Cubierta de proa en rampa suave
        quad4({x0, -W, z}, {x0, W, z}, {x1, W_bow, z1}, {x1, -W_bow, z1},
              lit(56, 60, 66, {-0.10, 0, -0.99}));
        // Costados de proa afinandose hacia el tajamar
        for (int s : {-1, 1}) {
            quad4({x0, s * W, z}, {x1, s * W_bow, z1},
                  {x1 - 4.0, s * 2.5, z_red}, {x0 - 16.0, s * (W_hull - 1.5), z_red},
                  lit(76, 82, 90, {0.5, s * 0.85, 0.1}));
            quad4({x0 - 16.0, s * (W_hull - 1.5), z_red}, {x1 - 4.0, s * 2.5, z_red},
                  {x1 - 6.0, s * 1.5, z_sea}, {x0 - 20.0, s * (W_hull - 2.5), z_sea},
                  lit(126, 38, 34, {0.5, s * 0.85, 0.1}));
        }
        // Frente de proa cerrado
        quad4({x1, -W_bow, z1}, {x1, W_bow, z1}, {x1 - 4.0, 2.5, z_red}, {x1 - 4.0, -2.5, z_red},
              lit(68, 74, 82, {1, 0, 0.2}));
    }

    // Estela de espuma viva detras de la popa
    const double wake_p = 0.88 + 0.12 * std::sin(GetTime() * 2.1);
    const double wk_k = 0.35 + 0.65 * day;
    quad(Vec3{S - 85.0, 0.0, z_sea - 0.55}, Vec3{85.0, 0.0, 0.0},
         Vec3{0.0, W_hull * 0.78 * wake_p, 0.0},
         Color{215, 228, 238, static_cast<unsigned char>(90 * wk_k)});
    quad(Vec3{S - 190.0, 0.0, z_sea - 0.52}, Vec3{75.0, 0.0, 0.0},
         Vec3{0.0, W_hull * 0.48, 0.0},
         Color{198, 216, 230, static_cast<unsigned char>(50 * wk_k)});

    // --- 2. Cubierta de vuelo por planchas antideslizantes ------------------
    constexpr int PLATES = 12;
    const double dp = (L - S) / PLATES;
    for (int i = 0; i < PLATES; ++i) {
        const double xc = S + (i + 0.5) * dp;
        quad(Vec3{xc, 0.0, z}, Vec3{dp * 0.5, 0.0, 0.0}, Vec3{0.0, W, 0.0},
             (i % 2 == 0) ? deck_base : deck_alt);
    }
    // Zona oscurecida de goma/frenada en popa y pista central
    quad(Vec3{25.0, 0.0, z - 0.02}, Vec3{75.0, 0.0, 0.0}, Vec3{0.0, 12.5, 0.0}, deck_skid);

    // --- 3. Pista axial alineada con el Su-57 (eje east = 0) ---------------
    // Bordes laterales de pista (blanco + linea de seguridad amarilla)
    for (double off : {-15.5, 15.5}) {
        quad(Vec3{(S + L) * 0.5, off, z - 0.04}, Vec3{(L - S) * 0.49, 0.0, 0.0},
             Vec3{0.0, 0.42, 0.0}, white_ln);
        quad(Vec3{(S + L) * 0.5, off + (off > 0 ? 1.4 : -1.4), z - 0.04},
             Vec3{(L - S) * 0.48, 0.0, 0.0}, Vec3{0.0, 0.28, 0.0}, yellow_ln);
    }
    // Borde perimetral de seguridad rojo/blanco en bordes de cubierta
    for (double off : {-(W - 1.2), W - 1.2}) {
        quad(Vec3{(S + L) * 0.5, off, z - 0.04}, Vec3{(L - S) * 0.49, 0.0, 0.0},
             Vec3{0.0, 0.35, 0.0}, red_ln);
    }
    // Teclas de umbral en popa (piano keys)
    for (double dy : {-11.0, -7.5, -4.0, 4.0, 7.5, 11.0}) {
        quad(Vec3{S + 10.0, dy, z - 0.04}, Vec3{7.0, 0.0, 0.0},
             Vec3{0.0, 1.0, 0.0}, white_ln);
    }
    // Linea central discontinua limpia
    for (double x = S + 24.0; x < L - 14.0; x += 22.0) {
        quad(Vec3{x + 5.5, 0.0, z - 0.04}, Vec3{5.5, 0.0, 0.0},
             Vec3{0.0, 0.40, 0.0}, white_ln);
    }
    // Rieles de lanzamiento (catapultas / guias de despegue) en proa
    for (double oy : {-10.0, 10.0}) {
        quad(Vec3{190.0, oy, z - 0.03}, Vec3{92.0, 0.0, 0.0}, Vec3{0.0, 0.26, 0.0}, cable_col);
        quad(Vec3{190.0, oy, z - 0.025}, Vec3{92.0, 0.0, 0.0}, Vec3{0.0, 0.65, 0.0}, yellow_ln);
    }
    // Numero de casco "57" pintado en cubierta de proa (trazos geometricos nitidos)
    {
        const double nx = L - 28.0, ny = -24.0, zn = z - 0.045;
        // '5'
        quad({nx + 8.0, ny - 3.5, zn}, {1.0, 0, 0}, {0, 3.2, 0}, white_ln);
        quad({nx + 4.5, ny - 6.0, zn}, {3.5, 0, 0}, {0, 0.9, 0}, white_ln);
        quad({nx + 1.5, ny - 3.5, zn}, {1.0, 0, 0}, {0, 3.2, 0}, white_ln);
        quad({nx - 2.0, ny - 1.0, zn}, {3.5, 0, 0}, {0, 0.9, 0}, white_ln);
        quad({nx - 5.0, ny - 3.5, zn}, {1.0, 0, 0}, {0, 3.2, 0}, white_ln);
        // '7'
        quad({nx + 8.0, ny + 4.5, zn}, {1.0, 0, 0}, {0, 3.2, 0}, white_ln);
        quad({nx + 1.5, ny + 7.0, zn}, {6.5, 0, 0}, {0, 0.9, 0}, white_ln);
    }

    // --- 4. Cables de frenado de acero (4 cables finos + anclajes amarillos) ---
    for (double cx_w : {-22.0, -8.0, 6.0, 20.0}) {
        quad(Vec3{cx_w, 0.0, z - 0.08}, Vec3{0.09, 0.0, 0.0}, Vec3{0.0, 15.0, 0.0}, cable_col);
        for (double s : {-15.4, 15.4})
            box(Vec3{cx_w, s, z - 0.16}, 0.55, 0.55, 0.16, 210, 170, 36);
    }

    // Deflectores de chorro (JBD) con paneles metalicos y puntales detras del despegue
    for (double jx : {10.0, 118.0}) {
        const double jy = (jx < 50.0) ? 0.0 : -10.0;
        quad(Vec3{jx, jy, z - 1.15}, Vec3{2.1, 0.0, -1.05}, Vec3{0.0, 4.4, 0.0}, steel_dk);
        for (double sy : {-2.8, 0.0, 2.8})
            DrawLine3D(to_rl({jx - 1.8, jy + sy, z}), to_rl({jx + 0.8, jy + sy, z - 1.9}),
                       lit(120, 126, 132, N_UP));
    }

    // Dos ascensores laterales de aeronaves a estribor con borde amarillo
    for (double ex : {16.0, 196.0}) {
        quad(Vec3{ex, W - 4.8, z - 0.03}, Vec3{12.0, 0.0, 0.0}, Vec3{0.0, 5.2, 0.0},
             lit(60, 66, 74, N_UP));
        quad(Vec3{ex, W - 9.9, z - 0.04}, Vec3{12.2, 0.0, 0.0}, Vec3{0.0, 0.25, 0.0}, yellow_ln);
    }

    // --- 5. Isla multinivel a estribor con sombreado direccional -----------
    const Vec3 isla{122.0, W - 7.8, z};
    // Base blindada de la isla
    box(isla + Vec3{0.0, 0.0, -6.5}, 28.0, 6.8, 6.5, 86, 92, 100);
    // Galeria de vuelo (air boss) volada hacia la cubierta
    box(isla + Vec3{5.0, -4.5, -12.5}, 12.0, 4.0, 2.4, 96, 102, 110);
    // Puente de mando superior + ventanales con brillo interior cian
    box(isla + Vec3{4.0, 0.0, -15.8}, 15.5, 5.4, 3.1, 100, 106, 114);
    const Color bridge_glass = (day < 0.45) ? Color{68, 178, 198, 255}
                                            : Color{28, 64, 78, 255};
    quad(isla + Vec3{19.65, 0.0, -16.0}, Vec3{0.0, 4.4, 0.0}, Vec3{0.0, 0.0, 1.25}, bridge_glass);
    quad(isla + Vec3{4.0, -5.55, -16.0}, Vec3{11.5, 0.0, 0.0}, Vec3{0.0, 0.0, 1.25}, bridge_glass);
    quad(isla + Vec3{-11.65, 0.0, -16.0}, Vec3{0.0, 4.0, 0.0}, Vec3{0.0, 0.0, 1.2}, bridge_glass);
    // Paneles de radar phased-array (AESA) y radomos esfericos
    quad(isla + Vec3{19.6, 0.0, -10.5}, Vec3{0.0, 3.6, 0.0}, Vec3{0.0, 0.0, 2.0},
         lit(138, 144, 152, {1, 0, 0}));
    DrawSphereEx(to_rl(isla + Vec3{11.5, 0.0, -20.6}), 2.1f, 10, 10, lit(192, 198, 206, N_UP));
    DrawSphereEx(to_rl(isla + Vec3{-5.0, 1.5, -20.0}), 1.4f, 8, 8, lit(186, 192, 200, N_UP));
    // Chimenea con remate carbonizado
    box(isla + Vec3{-15.0, 0.5, -15.2}, 7.2, 4.4, 4.4, 72, 78, 86);
    box(isla + Vec3{-15.0, 0.5, -19.8}, 6.6, 3.8, 0.5, 24, 26, 30);
    // Mastil principal con barra de radar giratoria y baliza roja
    const Vec3 mast_base = isla + Vec3{2.0, 0.0, -18.8};
    const Vec3 mast_top  = isla + Vec3{2.0, 0.0, -36.5};
    DrawCylinderEx(to_rl(mast_base), to_rl(mast_top), 1.35f, 0.45f, 8, lit(114, 120, 128, N_UP));
    // Verga transversal del mastil
    DrawCylinderEx(to_rl(isla + Vec3{2.0, -5.5, -29.0}), to_rl(isla + Vec3{2.0, 5.5, -29.0}),
                   0.35f, 0.35f, 6, lit(114, 120, 128, N_UP));
    const double rad_ang = GetTime() * 2.1;
    const Vec3 rdir{std::cos(rad_ang) * 5.6, std::sin(rad_ang) * 5.6, 0.0};
    DrawCylinderEx(to_rl(mast_top - rdir), to_rl(mast_top + rdir),
                   0.52f, 0.52f, 6, lit(192, 198, 206, N_UP));
    DrawSphereEx(to_rl(mast_top + Vec3{0.0, 0.0, -1.2}), 0.65f, 6, 8, Color{255, 55, 42, 255});

    // Dos monturas defensivas CIWS (proa estribor y popa babor)
    for (const Vec3& cp : {Vec3{L - 12.0, W - 3.5, z - 1.5}, Vec3{S + 14.0, -(W - 3.5), z - 1.5}}) {
        box(cp, 1.8, 1.8, 1.5, 86, 92, 98);
        DrawSphereEx(to_rl(cp + Vec3{0, 0, -2.2}), 1.05f, 8, 8, lit(210, 214, 218, N_UP));
    }

    // --- 6. Sistema optico de apontaje (OLS "meatball" a babor) ------------
    const Vec3 ols{44.0, -W + 1.8, z - 2.6};
    box(ols + Vec3{0.35, 0.0, 0.4}, 0.35, 3.8, 1.5, 28, 32, 38);
    DrawSphereEx(to_rl(ols), 0.55f, 6, 8, Color{255, 195, 40, 255});
    for (double dy : {-2.6, -1.5, 1.5, 2.6})
        DrawSphereEx(to_rl(ols + Vec3{0.0, dy, 0.0}), 0.38f, 5, 6, Color{50, 255, 130, 255});

    // --- 7. Luces de cubierta (atardecer / noche) --------------------------
    if (!(tod.daylight() < 0.52)) return;
    std::vector<std::pair<Vec3, Color>> luces;
    for (double d = S + 8.0; d <= L + 22.0; d += 22.0) {
        luces.push_back({Vec3{d, -W + 1.2, z - 0.7}, Color{255, 236, 190, 255}});
        luces.push_back({Vec3{d,  W - 1.2, z - 0.7}, Color{255, 236, 190, 255}});
    }
    for (double d = S + 16.0; d <= L - 10.0; d += 20.0)
        luces.push_back({Vec3{d, 0.0, z - 0.35}, Color{110, 210, 255, 255}});
    luces.push_back({mast_top + Vec3{0.0, 0.0, -1.5}, Color{255, 48, 36, 255}});
    BeginBlendMode(BLEND_ADDITIVE);
    for (const auto& l : luces)
        DrawSphereEx(to_rl(l.first), 2.8f, 4, 6,
                     Color{l.second.r, l.second.g, l.second.b, 64});
    EndBlendMode();
    for (const auto& l : luces)
        DrawSphereEx(to_rl(l.first), 0.72f, 4, 6, l.second);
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
    airfields.draw(dyn.pos, tod, terrain_mesh.view_distance(), cam.cam);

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
            // Sombra de silueta sobre el suelo, solo cerca y en tierra seca.
            const double alt = dyn.tel.altitude;
            if (alt < 600.0) {
                const double ground = env.terrain.deck_height(dyn.pos.x, dyn.pos.y);
                const double water = env.terrain.water_level(dyn.pos.x, dyn.pos.y);
                if (ground > 0.5 && water <= ground + 0.2)
                    model_su57.draw_shadow(pose, cam.cam, tod, ground + 0.12);
            }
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

void Simulator::prepare_effects() {
    // El FBO se crea con el tamano actual; si luego cambia, ensure_post lo
    // recrea. Lo caro de verdad es compilar el shader de post y el de explosion.
    ensure_post(GetScreenWidth(), GetScreenHeight());
    prepare_blast();
    prepare_puff();
}

void Simulator::ensure_post(int w, int h) {
    if (w <= 0 || h <= 0) return;
    if (!scene_ready_ || scene_tex_.texture.width != w
        || scene_tex_.texture.height != h) {
        if (scene_ready_) UnloadRenderTexture(scene_tex_);
        // RGBA8, no RGBA16F: medido en M1, el half float sube la mediana de
        // 8.6-10.1 ms a 14.9 ms. El bloom actual no justifica ese coste.
        scene_tex_ = LoadRenderTexture(w, h);
        SetTextureFilter(scene_tex_.texture, TEXTURE_FILTER_BILINEAR);
        scene_ready_ = true;
    }

    // Bloom a media resolucion. Dos FBO pequenos, no uno a pantalla completa.
    const int bw = std::max(1, w / 2);
    const int bh = std::max(1, h / 2);
    if (!bloom_ready_ || bloom_a_.texture.width != bw
        || bloom_a_.texture.height != bh) {
        if (bloom_ready_) {
            UnloadRenderTexture(bloom_a_);
            UnloadRenderTexture(bloom_b_);
        }
        bloom_a_ = LoadRenderTexture(bw, bh);
        bloom_b_ = LoadRenderTexture(bw, bh);
        SetTextureFilter(bloom_a_.texture, TEXTURE_FILTER_BILINEAR);
        SetTextureFilter(bloom_b_.texture, TEXTURE_FILTER_BILINEAR);
        bloom_ready_ = bloom_a_.id != 0 && bloom_b_.id != 0;
    }

    if (!post_ready_) {
        post_shader_ = pw::assets::loadShader("post");
        if (post_shader_.id != 0) {
            loc_post_[0] = GetShaderLocation(post_shader_, "uTexel");
            loc_post_[1] = GetShaderLocation(post_shader_, "uSpeed");
            loc_post_[2] = GetShaderLocation(post_shader_, "uGBlur");
            loc_post_[3] = GetShaderLocation(post_shader_, "uHitFlash");
            loc_post_[4] = GetShaderLocation(post_shader_, "uFlash");
            loc_post_[5] = GetShaderLocation(post_shader_, "uBloom");
            loc_post_[6] = GetShaderLocation(post_shader_, "uDaylight");
            loc_post_[7] = GetShaderLocation(post_shader_, "uAA");
            loc_post_bloom_tex_ = GetShaderLocation(post_shader_, "bloomTex");
        }
        bloom_shader_ = pw::assets::loadShader("bloom");
        if (bloom_shader_.id != 0) {
            loc_bloom_mode_ = GetShaderLocation(bloom_shader_, "uMode");
            loc_bloom_texel_ = GetShaderLocation(bloom_shader_, "uTexel");
        }
        post_ready_ = true;
    }
}

void Simulator::draw(int screen_w, int screen_h) {
    const Rectangle view = hud.view_rect(true, screen_w, screen_h);

    // IMPORTANTE: actualizar las 3 pantallas MFD ANTES de abrir BeginTextureMode(scene_tex_).
    // `update_mfds` usa su propio BeginTextureMode/EndTextureMode: llamarlo anidado
    // dentro de scene_tex_ desenlazaba el FBO y dejaba la vista en primera persona en negro.
    if (cam.mode == FlightCamera::COCKPIT && !show_wireframe && model_su57.ensure_loaded()) {
        Su57Pose mp{};
        mp.throttle       = controls.throttle;
        mp.afterburner    = dyn.tel.ab;
        mp.gear           = controls.gear;
        mp.alpha          = dyn.tel.alpha;
        mp.time           = dyn.t;
        mp.mach           = dyn.tel.mach;
        mp.altitude       = dyn.tel.altitude;
        mp.cas_kmh        = dyn.tel.cas * 3.6;
        mp.pitch_rad      = dyn.tel.pitch;
        mp.roll_rad       = dyn.tel.roll;
        mp.heading_deg    = std::fmod(dyn.tel.yaw * R2D + 360.0, 360.0);
        mp.nz             = dyn.tel.nz;
        mp.fuel_frac      = dyn.fuel / std::max(CFG.fuel_capacity, 1.0);
        mp.missiles_left  = weapons.missiles_left;
        mp.gun_rounds     = weapons.rounds;
        mp.flares_left    = weapons.flares_left;
        mp.hull_frac      = clampd(weapons.hull / 100.0, 0.0, 1.0);
        mp.radar_range_km = radar.range_m() / 1000.0;
        mp.rwr_track      = weapons.rwr_tracking;
        mp.rwr_launch     = weapons.rwr_launch;
        mp.locked         = weapons.locked;

        // Poblar contactos tacticos reales en el MFD central N036 Byelka
        const double rng = std::max(radar.range_m(), 4000.0);
        const double c_y = std::cos(-dyn.tel.yaw), s_y = std::sin(-dyn.tel.yaw);
        auto push_blip = [&](const Vec3& p, unsigned char kind) {
            if (mp.blip_count >= 24) return;
            const double dn = p.x - dyn.pos.x, de = p.y - dyn.pos.y;
            const double rx = (de * c_y - dn * s_y) / rng;
            const double ry = (de * s_y + dn * c_y) / rng;
            if (rx * rx + ry * ry > 1.0) return;
            mp.blips[mp.blip_count++] = Su57Pose::MfdBlip{
                static_cast<float>(rx), static_cast<float>(ry), kind
            };
        };
        for (const SamMissile& sm : weapons.sam_missiles) push_blip(sm.pos, 5);
        for (const Bandit& bd : weapons.bandits)
            if (bd.alive) push_blip(bd.pos, bd.ally ? 1 : 0);
        for (const SamBattery& sb : weapons.sams)
            if (sb.alive) push_blip(sb.pos, 2);
        for (const GroundTarget& gt : weapons.ground)
            if (gt.alive) push_blip(gt.pos, 3);
        for (const Contact& ct : contacts)
            if (ct.kind == Contact::AIRFIELD || ct.kind == Contact::CARRIER)
                push_blip(ct.pos_ned(), 4);

        model_su57.update_mfds(mp);
    }

    // El mundo: cielo, astros, escena 3D y relampago, en ese orden.
    auto draw_world = [&] {
        draw_sky_dome(tod, cam, dyn.tel.altitude, env.cloud_cover, dyn.t);
        draw_celestial(tod, cam.cam, dyn.tel.altitude, view);
        draw_scene(view);
        fx.draw_screen(env, view);
    };

    // --- Posproceso HDR: bloom, tone-mapping ACES, desenfoque por velocidad y G ---
    const double g = clampd(std::max(dyn.tel.gloc, dyn.tel.redout), 0.0, 1.0);
    const double g_blur = clampd((g - 0.14) / 0.55, 0.0, 1.0);
    const double speed_blur = flight_fx
        ? clampd((dyn.tel.mach - 0.65) / 1.15, 0.0, 1.0) : 0.0;
    const double hit_f = clampd(weapons.hit_flash, 0.0, 1.0);
    const double exp_f = clampd(weapons.fx.flash, 0.0, 1.0);

    ensure_post(screen_w, screen_h);
    if (flight_fx && scene_ready_ && post_shader_.id != 0) {
        BeginTextureMode(scene_tex_);
        ClearBackground(theme::VOID_);
        draw_world();
        EndTextureMode();

        // Bloom a media resolucion: bright pass, blur horizontal y blur
        // vertical. Antes eran 8 muestras de la escena a pantalla completa.
        if (bloom_ready_ && bloom_shader_.id != 0) {
            const float bw = static_cast<float>(bloom_a_.texture.width);
            const float bh = static_cast<float>(bloom_a_.texture.height);
            const Rectangle scene_src{0.0f, 0.0f,
                                      static_cast<float>(screen_w),
                                      -static_cast<float>(screen_h)};

            int mode = 0;
            BeginTextureMode(bloom_a_);
            ClearBackground(BLACK);
            BeginShaderMode(bloom_shader_);
            SetShaderValue(bloom_shader_, loc_bloom_mode_, &mode, SHADER_UNIFORM_INT);
            DrawTexturePro(scene_tex_.texture, scene_src,
                           Rectangle{0.0f, 0.0f, bw, bh}, Vector2{0, 0}, 0.0f, WHITE);
            EndShaderMode();
            EndTextureMode();

            mode = 1;
            const Rectangle bloom_src{0.0f, 0.0f, bw, -bh};
            const float hx[2] = {1.0f / bw, 0.0f};
            BeginTextureMode(bloom_b_);
            ClearBackground(BLACK);
            BeginShaderMode(bloom_shader_);
            SetShaderValue(bloom_shader_, loc_bloom_mode_, &mode, SHADER_UNIFORM_INT);
            SetShaderValue(bloom_shader_, loc_bloom_texel_, hx, SHADER_UNIFORM_VEC2);
            DrawTexturePro(bloom_a_.texture, bloom_src,
                           Rectangle{0.0f, 0.0f, bw, bh}, Vector2{0, 0}, 0.0f, WHITE);
            EndShaderMode();
            EndTextureMode();

            const float hy[2] = {0.0f, 1.0f / bh};
            BeginTextureMode(bloom_a_);
            ClearBackground(BLACK);
            BeginShaderMode(bloom_shader_);
            SetShaderValue(bloom_shader_, loc_bloom_mode_, &mode, SHADER_UNIFORM_INT);
            SetShaderValue(bloom_shader_, loc_bloom_texel_, hy, SHADER_UNIFORM_VEC2);
            DrawTexturePro(bloom_b_.texture, bloom_src,
                           Rectangle{0.0f, 0.0f, bw, bh}, Vector2{0, 0}, 0.0f, WHITE);
            EndShaderMode();
            EndTextureMode();

            // El bloom va en la unidad 1. SetShaderValueTexture siempre
            // enlaza en la 0, la misma que texture0 (la escena), y el post
            // acababa leyendo el bloom como si fuera la escena.
            rlActiveTextureSlot(1);
            rlEnableTexture(bloom_a_.texture.id);
            int bloom_unit = 1;
            if (loc_post_bloom_tex_ >= 0)
                SetShaderValue(post_shader_, loc_post_bloom_tex_, &bloom_unit,
                               SHADER_UNIFORM_INT);
            rlActiveTextureSlot(0);
        }

        const float texel[2] = {1.0f / std::max(screen_w, 1),
                                1.0f / std::max(screen_h, 1)};
        const float f_speed = static_cast<float>(speed_blur);
        const float f_gblur = static_cast<float>(g_blur);
        const float f_hit   = static_cast<float>(hit_f);
        const float f_flash = static_cast<float>(exp_f);
        const float f_bloom = (bloom_ready_ && bloom_shader_.id != 0) ? 0.55f : 0.0f;
        const float f_day   = static_cast<float>(clampd(tod.daylight(), 0.0, 1.0));
        // Cuando el post esta activo, el MSAA de la ventana no toca la escena.
        // FXAA da antialiasing real sobre el color base del FBO.
        const float f_aa    = aa ? 1.0f : 0.0f;
        if (loc_post_[0] >= 0) SetShaderValue(post_shader_, loc_post_[0], texel, SHADER_UNIFORM_VEC2);
        if (loc_post_[1] >= 0) SetShaderValue(post_shader_, loc_post_[1], &f_speed, SHADER_UNIFORM_FLOAT);
        if (loc_post_[2] >= 0) SetShaderValue(post_shader_, loc_post_[2], &f_gblur, SHADER_UNIFORM_FLOAT);
        if (loc_post_[3] >= 0) SetShaderValue(post_shader_, loc_post_[3], &f_hit, SHADER_UNIFORM_FLOAT);
        if (loc_post_[4] >= 0) SetShaderValue(post_shader_, loc_post_[4], &f_flash, SHADER_UNIFORM_FLOAT);
        if (loc_post_[5] >= 0) SetShaderValue(post_shader_, loc_post_[5], &f_bloom, SHADER_UNIFORM_FLOAT);
        if (loc_post_[6] >= 0) SetShaderValue(post_shader_, loc_post_[6], &f_day, SHADER_UNIFORM_FLOAT);
        if (loc_post_[7] >= 0) SetShaderValue(post_shader_, loc_post_[7], &f_aa, SHADER_UNIFORM_FLOAT);

        const Rectangle src{0.0f, 0.0f, static_cast<float>(screen_w),
                            -static_cast<float>(screen_h)};
        BeginShaderMode(post_shader_);
        DrawTextureRec(scene_tex_.texture, src, Vector2{0.0f, 0.0f}, WHITE);
        EndShaderMode();
        // Liberar la unidad 1 para que el resto del HUD use solo la 0.
        rlActiveTextureSlot(1);
        rlDisableTexture();
        rlActiveTextureSlot(0);
    } else if (g_blur > 0.01 && scene_ready_) {
        BeginTextureMode(scene_tex_);
        ClearBackground(theme::VOID_);
        draw_world();
        EndTextureMode();
        const Rectangle src{0.0f, 0.0f, static_cast<float>(screen_w),
                            -static_cast<float>(screen_h)};
        DrawTextureRec(scene_tex_.texture, src, Vector2{0.0f, 0.0f}, WHITE);
    } else {
        draw_world();
    }

    // Con el mapa abierto, el HUD se retira: el mapa es modal y dos capas de
    // instrumentos superpuestas no se leen. El mapa ya trae su propia cartela.
    if (!map.open) {
        if (show_radar && !hud.show_panel)
            radar.draw(view, dyn.tel, dyn.pos, env.terrain, contacts,
                       weapons.locked, weapons.lock_pos, &weapons);
        // Resplandor leve en todo el texto del HUD y de la interfaz de combate.
        ui::set_text_glow(true);
        hud.draw(*this, screen_w, screen_h);
        if (!dyn.tel.crashed && weapons.mission.phase != MissionPhase::DEBRIEF)
            draw_combat_ui(view);
        ui::set_text_glow(false);
    }
    // El mapa va por encima de TODO, incluido el HUD: mientras se consulta,
    // es lo unico que importa.
    map.draw(env.terrain, dyn.tel, dyn.pos, contacts, trail_,
             Rectangle{0.0f, 0.0f, static_cast<float>(screen_w),
                       static_cast<float>(screen_h)},
             &weapons, &airfields);
    draw_status_bar(view, screen_h);
    if (message_t > 0.0 && !dyn.tel.crashed) {
        const float cx = view.x + view.width * 0.5f;
        const float tw = ui::width(message.c_str(), 10.5f, 1.4f,
                                   ui::Weight::SemiBold);
        const Rectangle r{cx - tw * 0.5f - 18.0f, 94.0f, tw + 36.0f, 24.0f};
        ui::glass(r, 0.72f, 4.0f);
        ui::outline(r, theme::with_alpha(theme::PHOS_DIM, 160), 4.0f);
        ui::text_center(cx, 101.0f, message.c_str(), 10.5f, theme::PHOS_MID,
                        1.4f, ui::Weight::SemiBold);
    }
    if (weapons.mission.phase == MissionPhase::DEBRIEF && !dyn.tel.crashed)
        draw_debrief(view);
    if (dyn.tel.crashed) draw_death_screen(view);
}

}  // namespace su57
