#include "app/sim_loop.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>

#include "view/theme.hpp"

namespace su57 {

Simulator::Simulator()
    : dyn(env), terrain_mesh(env.terrain), forest(env.terrain),
      airfields(env.terrain),
      mesh_air(build_su57()), mesh_gear(build_gear()) {
    env.set_weather(0);          // cielo despejado por defecto
    contacts = world_contacts(env.terrain);
    // Las pistas son puntos de interes del mapa igual que el portaaviones:
    // se anaden a la misma lista para que radar y mapa las vean sin saber
    // que existe un modulo de aerodromos.
    for (const Airfield& f : airfields.all())
        contacts.push_back(Contact{f.north, f.east, f.elevation,
                                   Contact::AIRFIELD, f.name});
    start(false);
}

void Simulator::start(bool on_runway) {
    dyn.reset(!on_runway);
    fbw.reset();
    tvc.reset();
    trail_.clear();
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

    if (IsKeyDown(KEY_UP)) c.throttle = clampd(c.throttle + 0.55 * dt, 0.0, 1.0);
    if (IsKeyDown(KEY_DOWN)) c.throttle = clampd(c.throttle - 0.55 * dt, 0.0, 1.0);
    // La postcombustion solo entra con el gas al tope, como el detente real
    c.afterburner = IsKeyDown(KEY_LEFT_SHIFT) && c.throttle > 0.9;
    c.speedbrake = move_toward(c.speedbrake, IsKeyDown(KEY_B) ? 1.0 : 0.0,
                               2.0 * dt);
    c.brakes = move_toward(c.brakes, IsKeyDown(KEY_SPACE) ? 1.0 : 0.0,
                           4.0 * dt);

    // El canon se dispara con la tecla mantenida, no por pulsacion: la
    // cadencia la fija el arma (1 500 disparos por minuto), no el teclado ni
    // los fotogramas.
    weapons.track(dyn, contacts);
    // Con MAYUS pulsada, ENTER es el misil y no el canon. Sin esta
    // exclusion, cada lanzamiento soltaba ademas una rafaga mientras la tecla
    // seguia abajo, y gastaba balas sin que nadie lo pidiera.
    weapons.trigger((IsKeyDown(KEY_ENTER) || IsKeyDown(KEY_KP_ENTER))
                        && !IsKeyDown(KEY_LEFT_SHIFT),
                    dyn, dt);
}

void Simulator::key_events() {
    Controls& c = controls;
    if (IsKeyPressed(KEY_ESCAPE)) exit_to_menu = true;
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
    if (IsKeyPressed(KEY_G)) {
        c.gear = (c.gear > 0.5) ? 0.0 : 1.0;
        notify(c.gear > 0.5 ? "TREN ABAJO" : "TREN ARRIBA");
    }
    if (IsKeyPressed(KEY_V)) c.flaps = (c.flaps > 0.5) ? 0.0 : 1.0;
    if (IsKeyPressed(KEY_SPACE)) {
        // Tres estados con una tecla: mantener = freno de rueda, doble
        // pulsacion = estacionamiento, pulsar con el puesto = soltarlo.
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
    if (IsKeyPressed(KEY_TAB)) {
        radar.cycle_scale(IsKeyDown(KEY_LEFT_SHIFT) ? -1 : 1);
        notify(TextFormat("RADAR %.1f km", radar.range_m() / 1000.0));
    }
    // Alcance del radar con , y . TAB hace lo mismo.
    if (IsKeyPressed(KEY_COMMA) || IsKeyPressed(KEY_PERIOD)) {
        radar.cycle_scale(IsKeyPressed(KEY_COMMA) ? -1 : 1);
        notify(TextFormat("RADAR %.1f km", radar.range_m() / 1000.0));
    }
    if (IsKeyPressed(KEY_Y)) {
        show_radar = !show_radar;
        notify(show_radar ? "RADAR ON" : "RADAR OFF");
    }
    if (IsKeyPressed(KEY_M)) map.toggle();
    // El misil se suelta con SHIFT+ENTRAR: la M ahora despliega el mapa, y
    // un lanzamiento no puede compartir tecla con nada que se pulse a menudo.
    if (IsKeyPressed(KEY_ENTER) && IsKeyDown(KEY_LEFT_SHIFT))
        weapons.launch_missile(dyn);
    if (IsKeyPressed(KEY_L)) { weapons.reload(); notify("ARMAMENTO REPUESTO"); }
    // Panel con la I (de informacion). Estaba en TAB, que ya cambiaba el
    // alcance del radar: una pulsacion hacia las dos cosas a la vez.
    if (IsKeyPressed(KEY_I)) {
        hud.show_panel = !hud.show_panel;
        notify(hud.show_panel ? "PANEL DE DATOS ON" : "PANEL DE DATOS OFF");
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
        if (IsKeyPressed(KEY_ONE + k)) hud.page = k;

    // FOV con +/- y con la rueda (o dos dedos en el trackpad)
    if (IsKeyDown(KEY_EQUAL) || IsKeyDown(KEY_KP_ADD)) cam.zoom_fov(-0.6);
    if (IsKeyDown(KEY_MINUS) || IsKeyDown(KEY_KP_SUBTRACT)) cam.zoom_fov(0.6);
    const float wheel = GetMouseWheelMove();
    if (wheel != 0.0f) {
        // Con el mapa abierto, la rueda es del mapa: es lo que el usuario
        // esta mirando, y cambiar el campo de vision detras no se veria.
        if (map.open) map.zoom(wheel);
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
    return Rectangle{static_cast<float>(GetScreenWidth()) - 116.0f, 34.0f,
                     100.0f, 24.0f};
}

// --------------------------------------------------------------------------
// Un paso de integracion y su registro. Se aisla del reparto de subpasos
// porque el modo por lotes tiene que poder conducir la fisica con un h
// EXACTO: si el paso lo decidiera el reloj de la ventana, dos corridas
// iguales no darian el mismo archivo.
void Simulator::step_once(double h) {
    fbw.update(h, controls.pitch, controls.roll, controls.yaw,
               dyn.control_state(), dyn.tel.on_ground);
    dyn.step(h, controls, fbw, tvc);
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
    weapons.update(h, env.terrain);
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
    }
    // SONIDO: el gestor esta escrito (sound/sound.hpp) pero no hay muestras,
    // asi que la llamada queda comentada. Va aqui, con el reloj del dibujo,
    // porque el audio se actualiza por cuadro y no por paso de fisica.
    //   sound.update(dyn.tel, controls.throttle, dyn.tel.ab);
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

// Portaaviones. Volumen solido, no alambre: es el objeto que mas de cerca se
// mira del escenario (se despega y se aterriza en el), y una malla de lineas
// no da ninguna referencia de altura sobre la cubierta al recogerla.
void Simulator::draw_carrier() {
    const double L = Terrain::CARRIER_LEN, W = Terrain::CARRIER_HALF_W;
    const double z = -Terrain::CARRIER_DECK;
    const double day = clampd(tod.daylight(), 0.0, 1.0);
    const double k = 0.32 + 0.68 * day;
    auto tint = [k](int r, int g, int b) {
        return Color{static_cast<unsigned char>(clampd(r * k + 5, 0, 255)),
                     static_cast<unsigned char>(clampd(g * k + 6, 0, 255)),
                     static_cast<unsigned char>(clampd(b * k + 7, 0, 255)), 255};
    };
    // Dos triangulos horizontales a partir de centro y semiejes.
    auto quad = [](const Vec3& c, const Vec3& u, const Vec3& v, Color col) {
        const Vec3 a = c - u - v, b = c + u - v, d = c + u + v, e = c - u + v;
        DrawTriangle3D(to_rl(a), to_rl(b), to_rl(d), col);
        DrawTriangle3D(to_rl(a), to_rl(d), to_rl(e), col);
        DrawTriangle3D(to_rl(a), to_rl(d), to_rl(b), col);
        DrawTriangle3D(to_rl(a), to_rl(e), to_rl(d), col);
    };

    const Color cubierta = tint(48, 52, 58);
    const Color pintura = tint(206, 210, 198);
    const Color amarillo = tint(226, 188, 40);
    const Color casco = tint(30, 34, 40);

    // --- Casco -------------------------------------------------------------
    // El francobordo importa: sin volumen bajo la cubierta, el barco parece
    // una alfombra flotando y se pierde la referencia de altura al recoger.
    const double hull = 18.0;
    for (int s = -1; s <= 1; s += 2)
        quad(Vec3{L * 0.5 - 30.0, s * W, z + hull * 0.5},
             Vec3{L * 0.5 + 30.0, 0.0, 0.0}, Vec3{0.0, 0.0, hull * 0.5}, casco);
    quad(Vec3{L * 0.5 - 30.0, 0.0, z + hull}, Vec3{L * 0.5 + 30.0, 0.0, 0.0},
         Vec3{0.0, W, 0.0}, tint(22, 26, 32));
    // Proa en punta
    DrawTriangle3D(to_rl({L + 26.0, 0.0, z}), to_rl({L, -W, z}),
                   to_rl({L, W, z}), cubierta);
    DrawTriangle3D(to_rl({L + 26.0, 0.0, z}), to_rl({L, W, z}),
                   to_rl({L, -W, z}), cubierta);

    // --- Cubierta de vuelo -------------------------------------------------
    quad(Vec3{L * 0.5 - 30.0, 0.0, z}, Vec3{L * 0.5 + 30.0, 0.0, 0.0},
         Vec3{0.0, W, 0.0}, cubierta);

    // --- Pista angulada 9 grados -------------------------------------------
    // Es lo que permite que un aterrizaje fallido salga por delante del barco
    // en vez de estrellarse contra los aviones aparcados en proa.
    const double ang = 9.0 * D2R, t = std::tan(ang);
    const Vec3 ax{1.0, -t, 0.0};
    const double la = L - 30.0;
    for (double off : {-14.0, 14.0})
        quad(Vec3{-30.0 + la * 0.5, off - (la * 0.5) * t, z - 0.06},
             ax * (la * 0.5), Vec3{0.0, 0.7, 0.0}, pintura);
    // Eje de la pista angulada, a trazos
    for (double d = 0.0; d < la; d += 26.0)
        quad(Vec3{-30.0 + d + 7.0, -(d + 7.0) * t, z - 0.06},
             ax * 7.0, Vec3{0.0, 0.5, 0.0}, pintura);

    // --- Cables de frenado --------------------------------------------------
    for (double x : {70.0, 88.0, 106.0, 124.0})
        quad(Vec3{x, -x * t, z - 0.10}, Vec3{0.35, 0.0, 0.0},
             Vec3{0.0, 16.0, 0.0}, tint(180, 60, 40));

    // --- Catapultas de proa -------------------------------------------------
    for (double off : {-16.0, 12.0})
        quad(Vec3{L * 0.62, off, z - 0.06}, Vec3{L * 0.32, 0.0, 0.0},
             Vec3{0.0, 0.6, 0.0}, amarillo);

    // --- Isla ---------------------------------------------------------------
    // A estribor siempre, porque el trafico de la cubierta angulada va por
    // babor. En un portaaviones real no es una eleccion estetica.
    const Vec3 isla{L * 0.42, W - 9.0, z};
    quad(isla + Vec3{0, 0, -8.0}, Vec3{26.0, 0.0, 0.0}, Vec3{0.0, 8.0, 0.0},
         tint(70, 74, 80));
    for (int s = -1; s <= 1; s += 2)
        quad(isla + Vec3{0.0, s * 8.0, -8.0}, Vec3{26.0, 0.0, 0.0},
             Vec3{0.0, 0.0, 8.0}, tint(58, 62, 68));
    quad(isla + Vec3{-26.0, 0.0, -8.0}, Vec3{0.0, 8.0, 0.0},
         Vec3{0.0, 0.0, 8.0}, tint(52, 56, 62));
    quad(isla + Vec3{26.0, 0.0, -8.0}, Vec3{0.0, 8.0, 0.0},
         Vec3{0.0, 0.0, 8.0}, tint(52, 56, 62));
    // Mastil de radar
    DrawCylinderEx(to_rl(isla + Vec3{-6.0, 0.0, -16.0}),
                   to_rl(isla + Vec3{-6.0, 0.0, -34.0}), 1.1f, 0.5f, 6,
                   tint(110, 114, 120));

    // --- Luces --------------------------------------------------------------
    // De noche, un portaaviones es un rectangulo de luces en medio de la nada.
    if (!(tod.daylight() < 0.42)) return;
    std::vector<std::pair<Vec3, Color>> luces;
    for (double d = -30.0; d <= L; d += 22.0) {
        luces.push_back({Vec3{d, -W + 1.0, z - 1.0}, Color{255, 240, 200, 255}});
        luces.push_back({Vec3{d, W - 1.0, z - 1.0}, Color{255, 240, 200, 255}});
    }
    // Espejo de apontaje: la referencia optica de la senda de planeo
    luces.push_back({Vec3{40.0, -W + 6.0, z - 3.0}, Color{255, 190, 40, 255}});
    for (double d = 0.0; d < la; d += 18.0)
        luces.push_back({Vec3{-30.0 + d, -(-30.0 + d) * t, z - 0.5},
                         Color{120, 200, 255, 255}});
    BeginBlendMode(BLEND_ADDITIVE);
    for (const auto& l : luces)
        DrawSphereEx(to_rl(l.first), 2.6f, 4, 6,
                     Color{l.second.r, l.second.g, l.second.b, 60});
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
    // --- Trazadoras -------------------------------------------------------
    // Una de cada cinco balas de una cinta real lleva composicion pirotecnica
    // en el culote: arde en vuelo y deja ver la trayectoria. Ese es el color
    // de bengala, no un adorno.
    for (const Bullet& b : weapons.bullets) {
        const double f = clampd(1.0 - b.t / Bullet::LIFE, 0.0, 1.0);
        const Color hot{255, static_cast<unsigned char>(160 + 80 * f),
                        static_cast<unsigned char>(50 + 60 * f),
                        static_cast<unsigned char>(90 + 140 * f)};
        // El grosor crece con la distancia para que no desaparezca a 2 km,
        // donde el proyectil real mide una fraccion de pixel.
        const double d = glm::length(b.pos - dyn.pos);
        const double r = clampd(d * 0.0016, 0.10, 3.2);
        glow_segment(b.prev, b.pos, r, hot, 3);
        DrawLine3D(to_rl(b.prev), to_rl(b.pos), Color{255, 244, 214, 255});
    }

    // --- Misiles ----------------------------------------------------------
    for (const Missile& m : weapons.missiles) {
        // Estela con VOLUMEN. Una linea de un pixel no es humo: el humo es
        // una columna que se ensancha al alejarse del misil, porque lleva mas
        // tiempo expandiendose, y se desvanece a la vez. Dos cilindros por
        // tramo, uno opaco al nucleo y otro ancho y tenue alrededor, bastan
        // para que se lea como una columna y no como un alambre.
        const std::size_t n = m.trail.size();
        for (std::size_t i = 0; i + 1 < n; ++i) {
            const double age = 1.0 - static_cast<double>(i) / n;  // 1 = viejo
            const double r = 0.9 + 5.5 * age;      // se ensancha hacia atras
            const unsigned char a =
                static_cast<unsigned char>(clampd(150.0 * (1.0 - age), 8, 255));
            const Vector3 p0 = to_rl(m.trail[i]), p1 = to_rl(m.trail[i + 1]);
            DrawCylinderEx(p0, p1, static_cast<float>(r),
                           static_cast<float>(r * 0.86), 6,
                           Color{206, 206, 214, a});
            DrawCylinderEx(p0, p1, static_cast<float>(r * 2.1),
                           static_cast<float>(r * 1.8), 6,
                           Color{188, 190, 200,
                                 static_cast<unsigned char>(a / 3)});
        }
        if (!m.trail.empty())
            DrawCylinderEx(to_rl(m.trail.back()), to_rl(m.pos), 0.9f, 0.5f, 6,
                           Color{236, 236, 244, 210});

        const double v = glm::length(m.vel);
        if (v <= 1.0) continue;
        const Vec3 d = m.vel / v;

        // Cuerpo SOLIDO, no alambrico: un misil es el unico objeto de la
        // escena que se ve de cerca y en movimiento, y en malla se leeria
        // como un garabato. Cilindro mas cono de ojiva.
        const Vec3 tail = m.pos - d * 1.7, nose = m.pos + d * 1.5;
        DrawCylinderEx(to_rl(tail), to_rl(m.pos + d * 0.9), 0.19f, 0.19f, 8,
                       Color{188, 192, 198, 255});
        DrawCylinderEx(to_rl(m.pos + d * 0.9), to_rl(nose), 0.19f, 0.02f, 8,
                       Color{212, 216, 222, 255});
        // Aletas de control, en cruz
        const Vec3 ref = (std::fabs(d.z) < 0.9) ? Vec3{0.0, 0.0, 1.0}
                                                : Vec3{1.0, 0.0, 0.0};
        Vec3 p1 = glm::cross(d, ref);
        p1 /= std::max(glm::length(p1), 1e-6);
        const Vec3 p2 = glm::cross(d, p1);
        for (const Vec3& ax : {p1, -p1, p2, -p2})
            DrawTriangle3D(to_rl(tail), to_rl(tail + ax * 0.42),
                           to_rl(tail + d * 0.75), Color{150, 154, 160, 255});

        // Llama y resplandor mientras el cohete empuja
        if (m.t > 0.25 && m.t < 0.25 + Missile::BURN) {
            glow_segment(m.pos - d * 1.8, m.pos - d * 11.0, 0.55,
                         Color{255, 150, 40, 255}, 4);
            glow_segment(m.pos - d * 1.8, m.pos - d * 5.0, 0.30,
                         Color{255, 236, 200, 255}, 3);
        }
        // Aunque no empuje, sigue siendo visible a distancia
        glow_segment(m.pos - d * 1.7, m.pos + d * 1.5,
                     clampd(glm::length(m.pos - dyn.pos) * 0.0012, 0.22, 2.6),
                     Color{255, 190, 90, 200}, 2, 0.7);
    }

    // --- Explosiones ------------------------------------------------------
    for (const Blast& x : weapons.blasts) {
        const double r = x.radius();
        const double f = x.fade();
        const Vector3 c = to_rl(x.pos);

        // La bola se enfria: blanco -> amarillo -> naranja -> rojo. Es la
        // misma secuencia que un metal al rojo, y por el mismo motivo: lo que
        // se ve es radiacion termica, y su color depende de la temperatura.
        // Por eso el nucleo sigue blanco cuando el borde ya es rojo.
        const double heat = std::pow(f, 0.55);
        BeginBlendMode(BLEND_ADDITIVE);
        for (int k = 3; k >= 1; --k) {
            const double kf = k / 3.0;
            const Color col{
                255,
                static_cast<unsigned char>(clampd(250 * heat - 60 * kf, 0, 255)),
                static_cast<unsigned char>(clampd(210 * heat * heat - 90 * kf,
                                                  0, 255)),
                static_cast<unsigned char>(clampd(200 * f * (1.2 - 0.3 * kf),
                                                  0, 255))};
            DrawSphereEx(c, static_cast<float>(r * kf), 7, 10, col);
        }
        EndBlendMode();

        // El humo sobrevive a la bola y SUBE: esta mas caliente que el aire
        // de alrededor, asi que flota. Aparece cuando el fuego ya se apaga.
        if (x.t > x.life * 0.35) {
            const double s = (x.t - x.life * 0.35) / (x.life * 0.65);
            const unsigned char a =
                static_cast<unsigned char>(clampd(110 * (1.0 - s), 0, 255));
            DrawSphereEx(Vector3{c.x, c.y + static_cast<float>(s * r * 1.4f),
                                 c.z},
                         static_cast<float>(r * (1.0 + 0.9 * s)), 6, 9,
                         Color{58, 56, 54, a});
        }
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
}

void Simulator::draw_scene(Rectangle view) {
    // El plano lejano tiene que cubrir la malla entera y algo mas, o el
    // terreno se recortaria justo donde se disuelve en la bruma.
    cam.far_plane = std::max(12000.0, terrain_mesh.view_distance() * 1.25);
    // El suelo tiene que saber si hay nubes tapando el sol, o quedaria
    // iluminado a pleno mediodia bajo un cielo de tormenta.
    terrain_mesh.overcast = env.cloud_cover;
    forest.overcast = env.cloud_cover;
    cam.begin_3d();
    draw_horizon();
    terrain_mesh.draw(dyn.pos, tod);
    forest.draw(dyn.pos, tod);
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
    draw_weapons();

    // En cabina no se dibuja el propio avion: estas dentro de el
    const bool hide = (cam.mode == FlightCamera::COCKPIT);
    if (!hide) {
        const double tint = dyn.crashed ? 0.40 : 1.0;
        draw_wire_mesh(mesh_air, dyn.pos, dyn.quat, tint);
        if (controls.gear > 0.4)
            draw_wire_mesh(mesh_gear, dyn.pos, dyn.quat, tint);
        if (show_forces) draw_forces();
    }
    // Lo ultimo del mundo 3D: nubes y lluvia son translucidas y tienen que
    // componerse sobre todo lo demas ya dibujado.
    fx.draw_world(env, dyn.pos, dyn.tel.v_ned, tod);
    cam.end_3d();
}

// Tubo de rayos catodicos: dos capas. Una rejilla de
// lineas oscuras cada 3 pixeles, y un oscurecimiento de bordes hecho de anillos
// concentricos. Se calcula una vez por tamano de vista, no por fotograma.
static Texture2D make_crt(int w, int h) {
    constexpr int SPACING = 3;       // una linea oscura cada 3 pixeles
    constexpr int SCAN_A = 18;       // opacidad de cada linea
    constexpr int RINGS = 30;        // anillos del borde
    constexpr double VIG_A = 74.0;   // oscurecimiento maximo en el borde
    const int band = std::max(1, static_cast<int>(std::min(w, h) * 0.22 / RINGS));
    Image img = GenImageColor(w, h, BLANK);
    auto* px = static_cast<unsigned char*>(img.data);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            // Anillo del pixel: distancia al borde mas cercana, en grosores de anillo.
            const int d = std::min(std::min(x, w - 1 - x), std::min(y, h - 1 - y));
            const int ring = d / band;
            int a_v = 0;
            if (ring < RINGS && 2 * ring * band < std::min(w, h))
                a_v = static_cast<int>(VIG_A * std::pow(1.0 - ring / 30.0, 2.2));
            // Linea de barrido encima: composicion de negro sobre negro.
            const int a_s = (y % SPACING == 0) ? SCAN_A : 0;
            const int a = a_s + a_v - a_s * a_v / 255;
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
// escala de tiempo, por eso va siempre visible.
void Simulator::draw_status_bar(Rectangle view, int screen_h) {
    const int y = screen_h - 21;
    const int x0 = static_cast<int>(view.x);
    const int w = static_cast<int>(view.width);
    DrawRectangle(x0, y, w, 21, theme::INK);
    DrawRectangle(x0, y, w, 1, theme::PHOS_LOW);
    struct Bit { std::string text; Color col; };
    std::vector<Bit> bits = {
        {TextFormat("%3d FPS", GetFPS()), theme::STEEL},
        {TextFormat("FISICA %.0f HZ", PHYS_HZ), theme::STEEL},
        {TextFormat("T+%07.1f S", dyn.tel.t), theme::PHOS_MID},
        {TextFormat("ESCALA x%g", time_scale),
         time_scale < 1.0 ? theme::AMBER : theme::STEEL},
        {env.weather_name(), theme::CYAN_},
        {TextFormat("MASA %.0f KG", dyn.tel.mass), theme::STEEL},
    };
    if (paused) bits.push_back({"== PAUSA ==", theme::AMBER});
    int x = x0 + 14;
    for (const Bit& b : bits) {
        DrawText(b.text.c_str(), x, y + 5, 13, b.col);
        x += MeasureText(b.text.c_str(), 13) + 8;
        DrawRectangle(x, y + 5, 1, 9, theme::PHOS_LOW);
        x += 9;
    }
}

// Banner de perdida: con el avion caido, la escena muestra la causa y como
// volver a empezar. Sin el, el piloto no sabe si el simulador se ha colgado.
void Simulator::draw_crash_banner(Rectangle view) {
    const char* title = "PERDIDA DEL JET";
    std::string sub = dyn.tel.crash_reason;
    for (char& c : sub) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    sub += "   -   [R] REINICIAR";
    const int tw = MeasureText(title, 44);
    const int sw = MeasureText(sub.c_str(), 18);
    const int bw = std::max(tw, sw) + 60;
    const int bh = 88;
    const int cx = static_cast<int>(view.x + view.width / 2.0f);
    const int cy = static_cast<int>(view.y + view.height / 2.0f);
    DrawRectangle(cx - bw / 2, cy - 44, bw, bh, theme::VOID_);
    DrawRectangleLinesEx(Rectangle{static_cast<float>(cx - bw / 2),
                                   static_cast<float>(cy - 44),
                                   static_cast<float>(bw), static_cast<float>(bh)},
                         2.0f, theme::RED_);
    DrawText(title, cx - tw / 2, cy - 30, 44, theme::RED_);
    DrawText(sub.c_str(), cx - sw / 2, cy + 12, 18, theme::BONE);
}

void Simulator::draw(int screen_w, int screen_h) {
    const Rectangle view = hud.view_rect(panel_overlay, screen_w, screen_h);

    // El mundo: cielo, astros, escena 3D y relampago, en ese orden. Sol, luna
    // y estrellas van entre el degradado y el terreno, asi el terreno los
    // tapa al ponerse por delante sin compararlos en profundidad con nada. El
    // relampago va antes del HUD: ilumina el mundo, no los instrumentos.
    auto draw_world = [&] {
        draw_sky(tod, dyn.tel.altitude, env.cloud_cover, screen_w, screen_h);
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
    const double g = clampd(dyn.tel.gloc, 0.0, 1.0);
    const double blur = clampd((g - 0.12) / 0.5, 0.0, 1.0);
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

    hud.draw(*this, screen_w, screen_h);
    // El mapa va por encima de TODO, incluido el HUD: mientras se consulta,
    // es lo unico que importa.
    map.draw(env.terrain, dyn.tel, dyn.pos, contacts, trail_,
             Rectangle{0.0f, 0.0f, static_cast<float>(screen_w),
                       static_cast<float>(screen_h)});
    if (show_radar)
        radar.draw(view, dyn.tel, dyn.pos, env.terrain, contacts,
                   weapons.locked, weapons.lock_pos);
    draw_status_bar(view, screen_h);
    if (message_t > 0.0) {
        const int tw = MeasureText(message.c_str(), 14);
        const int x = static_cast<int>(view.x + view.width / 2) - tw / 2;
        DrawRectangle(x - 12, 84, tw + 24, 24, theme::PHOS);
        DrawText(message.c_str(), x, 89, 14, theme::VOID_);
    }
    if (dyn.tel.crashed) draw_crash_banner(view);
}

}  // namespace su57
