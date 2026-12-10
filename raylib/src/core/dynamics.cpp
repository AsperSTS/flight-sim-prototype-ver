#include "core/dynamics.hpp"

#include <Eigen/Dense>
#include <algorithm>
#include <cmath>

namespace su57 {

namespace {
Vec3 cross3(const Vec3& a, const Vec3& b) { return glm::cross(a, b); }
}  // namespace

// --------------------------------------------------------------------------
// Tensor de inercia con el producto Ixz, que acopla alabeo y guinada.
// Escala con la masa: con los depositos llenos el avion es mas perezoso.
Mat3 FlightDynamics::inertia() const {
    const double s = mass() / (CFG.empty_mass + CFG.fuel_capacity * 0.5
                               + CFG.payload);
    const double Ixx = CFG.Ixx * s, Iyy = CFG.Iyy * s;
    const double Izz = CFG.Izz * s, Ixz = CFG.Ixz * s;
    Mat3 I(0.0);
    I[0][0] = Ixx;  I[2][0] = -Ixz;
    I[1][1] = Iyy;
    I[0][2] = -Ixz; I[2][2] = Izz;
    return I;
}

// Angulo de ataque y de derrape a partir de la velocidad relativa al AIRE.
void FlightDynamics::aero_angles(const Vec3& vel_rel, double& alpha,
                                 double& beta, double& V) const {
    const double u = vel_rel.x, v = vel_rel.y, w = vel_rel.z;
    V = glm::length(vel_rel);
    if (V < 0.5) { alpha = 0.0; beta = 0.0; return; }
    alpha = std::atan2(w, std::fabs(u) > 1e-6 ? u : 1e-6);
    beta = std::asin(clampd(v / V, -1.0, 1.0));
}

ControlState FlightDynamics::control_state() const {
    ControlState s;
    s.tas = tel.tas;   s.qbar = tel.qbar;  s.rho = tel.rho;
    s.mass = tel.mass; s.weight = tel.weight;
    s.alpha = tel.alpha; s.beta = tel.beta;
    s.roll = tel.roll; s.pitch = tel.pitch;
    s.p = tel.p; s.q = tel.q; s.r = tel.r; s.nz = tel.nz;
    return s;
}

// --------------------------------------------------------------------------
// Tren de aterrizaje: muelle-amortiguador + modelo de neumatico.
//
// La parte horizontal es lo que decide si el avion rueda recto. FUERZA
// LATERAL POR ANGULO DE DERIVA: una rueda que avanza con un pequeno angulo
// respecto a su plano genera fuerza lateral casi proporcional a ese angulo,
// hasta saturar en mu*Fn (a ~7 grados ya derrapa).
//
// Sin este modelo, una racha lateral hacia que la estabilidad de veleta
// guinase el avion sin oposicion: 387 m de desvio y 95 grados en 20 s.
void FlightDynamics::ground(const Vec3& pos, const Vec3& vel,
                            const Vec3& om, const Mat3& C, const Ctrl& ctrl,
                            Vec3& F, Vec3& M, bool& on_ground,
                            double& total_load) const {
    // `deck_height` da la cubierta del portaaviones si se esta sobre el, y
    // la del terreno si no. Asi la cubierta es solida.
    const double terrain_h = env_.terrain.deck_height(pos.x, pos.y);
    const double altitude = -pos.z;
    const double gear_ext = ctrl.gear;
    const double h = CFG.gear_static_height;
    F = Vec3{0.0};
    M = Vec3{0.0};
    total_load = 0.0;
    on_ground = false;

    double mu_roll = CFG.tire_mu_roll;
    const double mu_brake = CFG.tire_mu_brake;
    double mu_side = CFG.tire_mu_side;
    if (!env_.terrain.on_runway(pos.x, pos.y)) {
        mu_roll += 0.09;     // fuera de pista: terreno blando
        mu_side *= 0.75;     // y menos agarre lateral
    }
    const double brakes = ctrl.brakes;
    const double steer_ang = ctrl.steer;

    for (const GearContact& gc : CFG.gear_contacts) {
        // Con el tren recogido el "punto de contacto" es la propia panza
        const double k = (gear_ext > 0.05) ? gear_ext : 0.15;
        const Vec3 cp{gc.x * k, gc.y * k, h * k};
        const Vec3 r_ned = dcm_mul_T(C, cp);
        const double pen = terrain_h - (altitude - r_ned.z);
        if (pen <= 0.0) continue;
        on_ground = true;

        // --- Reaccion normal ----------------------------------------------
        const Vec3 v_pt = dcm_mul_T(C, vel + cross3(om, cp));
        const double v_normal = -v_pt.z;
        double Fn = CFG.gear_stiffness * pen - CFG.gear_damping * v_normal;
        Fn = std::max(Fn, 0.0);
        if (gear_ext < 0.5) Fn *= 3.0;   // aterrizaje de panza: brutal
        total_load += Fn;
        if (Fn < 1.0) continue;

        // --- Marco de la rueda ---------------------------------------------
        const double ang = gc.steerable ? steer_ang : 0.0;
        Vec3 fwd = dcm_mul_T(C, Vec3{std::cos(ang), std::sin(ang), 0.0});
        Vec3 side = dcm_mul_T(C, Vec3{-std::sin(ang), std::cos(ang), 0.0});
        // Proyectadas al plano del suelo: una rueda rueda sobre el suelo,
        // no sobre el plano del avion.
        fwd.z = 0.0;
        side.z = 0.0;
        const double nf = glm::length(fwd), ns = glm::length(side);
        if (nf < 1e-6 || ns < 1e-6) continue;
        fwd /= nf;
        side /= ns;

        const Vec3 v_h{v_pt.x, v_pt.y, 0.0};
        const double v_fwd = glm::dot(v_h, fwd);
        const double v_side = glm::dot(v_h, side);

        // --- Fuerza longitudinal: rodadura o frenado ------------------------
        const double mu_long =
            mu_roll + brakes * gc.brake_share * (mu_brake - mu_roll);
        // tanh evita el chirrido numerico al cruzar v = 0: la fuerza pasa
        // suavemente por cero en vez de dar un salto de signo.
        const double F_long = -std::tanh(v_fwd / 0.4) * mu_long * Fn;

        // --- Fuerza lateral: modelo de neumatico ----------------------------
        // El +0.6 del denominador evita que a velocidad casi nula el angulo
        // de deriva se dispare a 90 grados por ruido.
        const double slip = std::atan2(v_side, std::fabs(v_fwd) + 0.6);
        const double F_side =
            -clampd(CFG.tire_cornering * slip, -mu_side, mu_side) * Fn;

        const Vec3 F_ned = Vec3{0.0, 0.0, -Fn} + fwd * F_long + side * F_side;
        const Vec3 F_b = dcm_mul(C, F_ned);
        F += F_b;
        M += cross3(cp, F_b);
    }

    // --- Roce de la estructura contra el suelo -----------------------------
    // Puntas de ala, cola y morro. Solo actuan si de verdad tocan, pero
    // cuando lo hacen impiden que el avion siga girando sobre su eje.
    //
    // Sin esto, con viento de tormenta el avion se ponia boca abajo en la
    // pista (177 grados de alabeo): nada se oponia una vez que las ruedas
    // del lado alto se despegaban. Un ala tocando el asfalto es exactamente
    // lo que lo impide en la realidad.
    for (const ScrapePoint& sp : CFG.scrape_points) {
        const Vec3 cp{sp.x, sp.y, sp.z};
        const Vec3 r_ned = dcm_mul_T(C, cp);
        const double pen = terrain_h - (altitude - r_ned.z);
        if (pen <= 0.0) continue;
        on_ground = true;
        const Vec3 v_pt = dcm_mul_T(C, vel + cross3(om, cp));
        double Fn = CFG.gear_stiffness * sp.hardness * pen
                    - CFG.gear_damping * sp.hardness * (-v_pt.z);
        Fn = std::max(Fn, 0.0);
        if (Fn < 1.0) continue;
        total_load += Fn;
        const Vec3 v_h{v_pt.x, v_pt.y, 0.0};
        const double s = glm::length(v_h);
        // Raspar es friccion pura de deslizamiento, sin direccion
        Vec3 F_ned{0.0, 0.0, -Fn};
        if (s > 0.1) F_ned -= (v_h / s) * sp.friction * Fn;
        const Vec3 F_b = dcm_mul(C, F_ned);
        F += F_b;
        M += cross3(cp, F_b);
    }
}

// --------------------------------------------------------------------------
// Corazon del simulador: calcula las derivadas del estado.
FlightDynamics::Deriv FlightDynamics::derivatives(const State& s,
                                                  const Ctrl& ctrl,
                                                  bool record) {
    const Mat3 C = quat_to_dcm(s.quat);         // NED -> cuerpo
    const double altitude = -s.pos.z;
    const AtmoState atm = env_.atmo(altitude);
    const double g = gravity(altitude);
    const double m = mass();

    // --- Velocidad relativa al AIRE (lo unico que genera aerodinamica) ---
    const Vec3 vel_ned = dcm_mul_T(C, s.vel);
    const Vec3 vel_rel = s.vel - dcm_mul(C, wind_ned_);
    double alpha, beta, V;
    aero_angles(vel_rel, alpha, beta, V);
    const double mach = V / atm.a;
    const double qbar = 0.5 * atm.rho * V * V;

    // --- Efecto suelo -----------------------------------------------------
    // Cerca del suelo el ala no puede desprender su torbellino libremente:
    // el arrastre inducido cae y el avion "flota" en el aterrizaje.
    const double agl = altitude - env_.terrain.deck_height(s.pos.x, s.pos.y);
    const double h_b = std::max(agl, 0.1) / CFG.span;
    double ge = 1.0;
    if (h_b < 1.2) {
        const double x = 16.0 * h_b;
        ge = (x * x) / (1.0 + x * x);
    }
    ge = clampd(ge, 0.45, 1.0);

    // --- Razones angulares adimensionales (frecuencia reducida) ----------
    const double p = s.omega.x, q_rate = s.omega.y, r = s.omega.z;
    double p_hat = 0.0, q_hat = 0.0, r_hat = 0.0;
    if (V > 5.0) {
        p_hat = p * CFG.span / (2.0 * V);
        q_hat = q_rate * CFG.mac / (2.0 * V);
        r_hat = r * CFG.span / (2.0 * V);
    }

    // --- Coeficientes ------------------------------------------------------
    LiftResult LR = aero.lift_coefficient(alpha, mach);
    // Los flaps aumentan la curvatura del perfil; el estabilizador, al pedir
    // morro arriba, hace fuerza hacia abajo y resta sustentacion.
    double CL = LR.cl + 0.42 * ctrl.flaps - 0.28 * ctrl.de;
    const DragResult DR = aero.drag_coefficient(CL, alpha, mach, beta, ge,
                                                ctrl.speedbrake, ctrl.gear,
                                                ctrl.flaps);
    const double Cm = aero.pitching_moment(alpha, mach, CL, q_hat, ctrl.de,
                                           ctrl.flaps);
    const LateralResult LM = aero.lateral_moments(beta, p_hat, r_hat, ctrl.da,
                                                  ctrl.dr, alpha, mach);

    const double S = CFG.wing_area;
    const double lift = qbar * S * CL;
    const double drag = qbar * S * DR.cd;
    const double side = qbar * S * LM.CY;

    // --- De ejes viento a ejes cuerpo -------------------------------------
    const double ca = std::cos(alpha), sa = std::sin(alpha);
    const double cb = std::cos(beta), sb = std::sin(beta);
    const Vec3 F_aero{
        -drag * ca * cb - side * ca * sb + lift * sa,
        -drag * sb + side * cb,
        -drag * sa * cb - side * sa * sb - lift * ca
    };

    // --- Propulsion --------------------------------------------------------
    const double thrust = prop.thrust;
    const double tp = tvc_ ? tvc_->pitch : 0.0;
    const double ty = tvc_ ? tvc_->yaw : 0.0;
    // tp > 0 desvia el chorro de forma que el morro sube: la reaccion empuja
    // la cola hacia abajo (+z cuerpo) y hacia la izquierda (-y).
    const Vec3 F_thrust{thrust * std::cos(tp) * std::cos(ty),
                        -thrust * std::sin(ty),
                        thrust * std::sin(tp)};

    // --- Gravedad ----------------------------------------------------------
    // El peso siempre apunta abajo en NED; la matriz lo pone en ejes cuerpo.
    // Con el avion invertido sale hacia el techo de la cabina sin ningun if.
    const Vec3 F_grav = dcm_mul(C, Vec3{0.0, 0.0, m * g});

    // --- Tierra en rotacion -------------------------------------------------
    // Coriolis: en el hemisferio norte desvia a la derecha. Sobre 1 000 km
    // son varios kilometros de error; por eso la navegacion inercial lo
    // corrige explicitamente.
    const Vec3 omega_e_ned{OMEGA_EARTH * std::cos(lat_), 0.0,
                           -OMEGA_EARTH * std::sin(lat_)};
    const Vec3 omega_e_b = dcm_mul(C, omega_e_ned);
    const Vec3 a_coriolis = -2.0 * cross3(omega_e_b, s.vel);
    // Efecto Eotvos: volar rapido "alivia" peso, porque moverse sobre una
    // esfera ya es moverse en circulo.
    const double vh2 = vel_ned.x * vel_ned.x + vel_ned.y * vel_ned.y;
    const Vec3 a_transport =
        dcm_mul(C, Vec3{0.0, 0.0, -vh2 / (R_EARTH + altitude)});
    const Vec3 F_earth = m * (a_coriolis + a_transport);

    // --- Reaccion del suelo -------------------------------------------------
    Vec3 F_gear, M_gear;
    bool on_ground;
    double gear_load;
    ground(s.pos, s.vel, s.omega, C, ctrl, F_gear, M_gear, on_ground,
           gear_load);

    const Vec3 F_total = F_aero + F_thrust + F_grav + F_earth + F_gear;

    // --- Momentos -----------------------------------------------------------
    double L_m = qbar * S * CFG.span * LM.Cl;
    double M_m = qbar * S * CFG.mac * Cm;
    double N_m = qbar * S * CFG.span * LM.Cn;

    // Empuje vectorial: las toberas estan 8.4 m tras el CG, asi que una
    // pequena desviacion da un par enorme. Con 147 kN por motor, 16 grados
    // dan ~680 kN m: mas que los estabilizadores a baja velocidad. Ese es
    // todo el punto del empuje vectorial.
    const double arm_x = 8.4;
    M_m += thrust * std::sin(tp) * arm_x;
    N_m += thrust * std::sin(ty) * arm_x;
    if (prop.failed[0] != prop.failed[1]) {
        const double sgn = prop.failed[0] ? 1.0 : -1.0;
        N_m += sgn * thrust * CFG.engine_arm_y;
    }

    // Efecto giroscopico: los compresores giran a 14 000 rpm; al cabecear,
    // su momento angular genera guinada.
    const Vec3 h_rot{prop.rotor_momentum(), 0.0, 0.0};
    const Vec3 M_gyro = -cross3(s.omega, h_rot);
    const Vec3 M_total = Vec3{L_m, M_m, N_m} + M_gyro + M_gear;

    // --- Newton-Euler --------------------------------------------------------
    // El termino -w x v es la aceleracion centripeta vista desde el avion.
    const Vec3 acc = F_total / m - cross3(s.omega, s.vel);

    const Mat3 I = inertia();
    // Iw en ejes cuerpo. La matriz tiene Ixz fuera de la diagonal, asi que
    // NO basta con multiplicar componente a componente.
    const Vec3 Iw = dcm_mul(I, s.omega);
    const Vec3 rhs = M_total - cross3(s.omega, Iw);
    // Se resuelve con Eigen (LU con pivoteo parcial), el metodo estandar
    // para sistemas densos de 3x3.
    Eigen::Matrix3d Ie;
    Ie << I[0][0], I[1][0], I[2][0],
          I[0][1], I[1][1], I[2][1],
          I[0][2], I[1][2], I[2][2];
    const Eigen::Vector3d be(rhs.x, rhs.y, rhs.z);
    const Eigen::Vector3d we = Ie.partialPivLu().solve(be);
    const Vec3 omega_dot{we(0), we(1), we(2)};

    if (record) {
        rec_pos_ = s.pos;
        Telemetry& T = tel;
        T.alpha = alpha; T.beta = beta;
        T.tas = V; T.mach = mach; T.qbar = qbar;
        T.rho = atm.rho; T.temp = atm.T; T.press = atm.p; T.sound = atm.a;
        T.CL = CL; T.CD = DR.cd; T.Cm = Cm;
        T.CD_para = DR.cd_para; T.CD_ind = DR.cd_ind; T.CD_wave = DR.cd_wave;
        T.lift = lift; T.drag = drag; T.side = side;
        T.thrust = thrust; T.weight = m * g;
        T.stalled = LR.stalled; T.on_ground = on_ground;
        T.gear_load = gear_load; T.ground_effect = ge;
        T.agl = agl; T.altitude = altitude;
        T.v_ned = vel_ned; T.wind_ned = wind_ned_;
        T.reynolds = atm.rho * V * CFG.mac / std::max(atm.mu, 1e-9);

        // Vectores de fuerza en NED, para dibujarlos
        const Vec3 F_lift_b{lift * sa, 0.0, -lift * ca};
        const Vec3 F_drag_b{-drag * ca * cb, -drag * sb, -drag * sa * cb};
        T.F_lift_ned = dcm_mul_T(C, F_lift_b);
        T.F_drag_ned = dcm_mul_T(C, F_drag_b);
        T.F_thrust_ned = dcm_mul_T(C, F_thrust);
        T.F_weight_ned = Vec3{0.0, 0.0, m * g};
        T.F_net_ned = dcm_mul_T(C, F_total);
        T.net_force = glm::length(F_total);

        // Factor de carga: lo que marca el acelerometro. La GRAVEDAD NO
        // APARECE: en caida libre marca cero aunque la gravedad actue. Es el
        // principio de equivalencia.
        const Vec3 F_spec = (F_aero + F_thrust + F_gear) / m;
        T.nx = F_spec.x / G0;
        T.ny = F_spec.y / G0;
        T.nz = -F_spec.z / G0;
        T.n_total = glm::length(F_spec) / G0;
        T.coriolis = glm::length(m * a_coriolis);
    }

    return Deriv{dcm_mul_T(C, s.vel), acc, quat_derivative(s.quat, s.omega),
                 omega_dot};
}

}  // namespace su57

// ==========================================================================
namespace su57 {

void FlightDynamics::set_crash(const std::string& reason) {
    crashed = true;
    crash_reason = reason;
}

// Magnitudes derivadas que solo se necesitan una vez por cuadro.
void FlightDynamics::post(double dt, const Controls& c) {
    Telemetry& T = tel;
    T.t = t;
    const AtmoState atm = env_.atmo(-pos.z);
    const Mat3 C = quat_to_dcm(quat);
    const Vec3 vel_ned = dcm_mul_T(C, vel);

    T.altitude = -pos.z;
    T.agl = T.altitude - env_.terrain.deck_height(pos.x, pos.y);
    T.gs = std::hypot(vel_ned.x, vel_ned.y);
    T.vs = -vel_ned.z;
    T.cas = cas_from_tas(T.tas, atm);
    T.eas = eas_from_tas(T.tas, atm.rho);
    euler_from_quat(quat, T.roll, T.pitch, T.yaw);
    T.p = omega.x; T.q = omega.y; T.r = omega.z;
    T.mass = mass();
    T.fuel = fuel;
    T.egt = prop.egt;
    T.fuel_flow = prop.fuel_flow;
    T.spool = prop.spool;
    T.ab = prop.ab_spool;
    T.skin_temp = thermal.skin_temp;
    T.stag_temp = thermal.stagnation;
    T.heat_flux = thermal.heat_flux;
    T.ld_ratio = (T.drag > 1.0) ? T.lift / T.drag : 0.0;

    const double speed = glm::length(vel_ned);
    T.gamma = (speed > 1.0)
                  ? std::asin(clampd(-vel_ned.z / speed, -1.0, 1.0))
                  : 0.0;

    // --- Viraje: centripeta vs centrifuga --------------------------------
    // La componente de la fuerza neta PERPENDICULAR a la velocidad es la
    // centripeta: la unica que curva la trayectoria. La "centrifuga" que
    // siente el piloto es su reaccion en el marco no inercial del avion, y
    // por eso no se calcula: no es una fuerza.
    //
    // Se mide en TRES dimensiones. Antes se tomaban solo las componentes
    // horizontales y se dividia por la velocidad horizontal, lo que es
    // correcto en un viraje nivelado y un disparate en cualquier otra cosa:
    // al encabritar, la velocidad horizontal tiende a cero y el cociente
    // explota. Un tiron de 7 g daba "659 gr/s" cuando la fisica dice 20.
    // La curvatura de la trayectoria es |a_perp| / V con V la velocidad
    // TOTAL, que en vuelo nunca se acerca a cero. En un viraje nivelado
    // coincide exactamente con la formula antigua, porque ahi la aceleracion
    // perpendicular ya es horizontal.
    if (speed > 5.0) {
        const Vec3 vhat = vel_ned / speed;
        // Proyeccion ortogonal: quita la parte que acelera o frena
        const Vec3 F_perp = T.F_net_ned - vhat * glm::dot(T.F_net_ned, vhat);
        T.centripetal = glm::length(F_perp);
        T.F_centripetal_ned = F_perp;
        const double a_c = T.centripetal / std::max(T.mass, 1.0);
        T.turn_radius = (a_c > 0.01) ? (speed * speed / a_c) : 1e30;
        T.turn_rate = a_c / speed;
        // El alabeo "necesario" solo tiene sentido para un viraje en el
        // plano horizontal, asi que usa la parte horizontal de la centripeta.
        const double a_h = std::hypot(F_perp.x, F_perp.y)
                           / std::max(T.mass, 1.0);
        T.bank_required = std::atan2(a_h, G0);
    } else {
        T.centripetal = 0.0;
        T.turn_radius = 1e30;
        T.turn_rate = 0.0;
        T.F_centripetal_ned = Vec3{0.0};
    }

    // --- Energia -----------------------------------------------------------
    // Altura de energia: la altitud que alcanzaria convirtiendo toda su
    // velocidad en altura. Es LA moneda del combate aereo.
    T.energy_height = T.altitude + T.tas * T.tas / (2.0 * G0);
    if (T.weight > 1.0) T.ps = T.tas * (T.thrust - T.drag) / T.weight;

    // --- Limites de la envolvente -------------------------------------------
    T.over_g = !arcade_mode && ((T.nz > CFG.n_limit_pos) || (T.nz < CFG.n_limit_neg));
    T.over_q = !arcade_mode && (T.qbar > CFG.q_limit);
    T.over_temp = !arcade_mode && (T.skin_temp > CFG.skin_temp_limit);

    // --- Fisiologia: G-LOC (+G blackout) y Redout (-G) ----------------------
    // Independiente de la camara: mismos umbrales en cabina y en 3a persona.
    const double gt = arcade_mode ? std::max(g_tolerance * 3.2, 2.8)
                                  : std::max(g_tolerance, 0.1);
    const double gz = T.nz;
    const double umbral_pos = 4.5 * gt;
    const double umbral_neg = -1.8 * gt;
    if (gz > umbral_pos) {
        g_exposure_ += (gz - umbral_pos) * dt * 0.28 / gt;
    } else {
        g_exposure_ -= dt * 0.55;
    }
    if (gz < umbral_neg) {
        g_neg_exposure_ += (umbral_neg - gz) * dt * 0.50 / gt;
    } else {
        g_neg_exposure_ -= dt * 0.60;
    }
    g_exposure_ = clampd(g_exposure_, 0.0, 3.0);
    g_neg_exposure_ = clampd(g_neg_exposure_, 0.0, 2.5);
    T.gloc = clampd(g_exposure_ / 2.0, 0.0, 1.0);
    T.redout = clampd(g_neg_exposure_ / 1.8, 0.0, 1.0);

    // --- Colision y rotura ---------------------------------------------------
    if (!crashed) {
        // El centro de gravedad por debajo de la superficie es SIEMPRE un
        // impacto, toque lo que toque. Antes se exigia ademas no estar "en
        // tierra", y como algun punto de contacto casi siempre penetra
        // cuando el CG ya lo ha hecho, la comprobacion no saltaba nunca en
        // ese caso: el choque se dejaba al muelle del tren, que respondia en
        // proporcion a la penetracion. Con el CG 1 800 m bajo el suelo eso
        // eran 18 000 g antes de declarar "tren colapsado".
        const bool water = env_.terrain.over_water(pos.x, pos.y);
        if (T.agl < 0.0)
            set_crash(water ? "Impacto contra el agua" : "Impacto contra el terreno");
        // Tocar el agua es el fin del vuelo a cualquier velocidad: el tren
        // no rueda sobre ella, se clava, y el avion vuelca de morro.
        //
        // `on_ground` se registra al PRINCIPIO del paso RK4, asi que el agua
        // hay que buscarla en esa misma posicion. Mezclarlo con la del final
        // estrellaba cada despegue: en el paso en que el avion cruza la proa,
        // el contacto aun es la cubierta pero la posicion final ya esta sobre
        // el mar. Y un umbral de altura tampoco sirve: con el morro picado
        // lo primero que toca es el punto de roce de la nariz, no las ruedas.
        else if (T.on_ground && env_.terrain.over_water(rec_pos_.x, rec_pos_.y))
            set_crash("Impacto contra el agua");
        else if (T.on_ground && c.gear < 0.5 && T.tas > 30.0 && !arcade_mode)
            set_crash("Aterrizaje sin tren");
        else if (T.gear_load > (arcade_mode ? 6.0e6 : 2.4e6))
            set_crash("Tren de aterrizaje colapsado");
        else if (!arcade_mode && (T.nz > 13.0 || T.nz < -6.0))
            set_crash("Rotura estructural por factor de carga");
        else if (!arcade_mode && T.qbar > CFG.q_limit * 1.75)
            set_crash("Rotura por presion dinamica");
        else if (!arcade_mode && T.skin_temp > 900.0)
            set_crash("Fallo estructural por temperatura");
    }
    T.crashed = crashed;
    T.crash_reason = crash_reason;
}

// --------------------------------------------------------------------------
void FlightDynamics::step(double dt, const Controls& c, FlyByWire& fbw,
                          ThrustVectoring& tvc) {
    tvc_ = &tvc;
    const AtmoState atm = env_.atmo(-pos.z);
    const Mat3 C = quat_to_dcm(quat);
    const Vec3 vel_rel_prev = vel - dcm_mul(C, wind_ned_);
    const double V_prev = glm::length(vel_rel_prev);
    const double mach_prev = V_prev / atm.a;

    // Viento y turbulencia: son ENTRADAS externas, no parte del estado
    // dinamico. Evaluarlas dentro del RK4 (cuatro veces con ruido distinto)
    // romperia la hipotesis del metodo, que asume que f es determinista.
    wind_ned_ = env_.air_velocity(pos, dt, V_prev);

    // Motor y termica: constantes de tiempo de segundos, muy lentas frente
    // al paso. Se integran aparte (multitasa) y se ahorran 4 evaluaciones.
    prop.arcade_mode = arcade_mode;
    prop.update(dt, c.throttle, c.afterburner, atm, mach_prev);
    thermal.update(dt, atm, mach_prev, V_prev);
    fuel = std::max(0.0, fuel - prop.fuel_flow * dt);
    if (fuel <= 0.0) {
        prop.thrust = 0.0;
        prop.spool *= 0.9;
    }

    const double qbar_prev = 0.5 * atm.rho * V_prev * V_prev;
    tvc.update(dt, fbw.elevator, fbw.rudder, qbar_prev, CFG.tvc_limit,
               tel.on_ground, tel.alpha);

    // --- Direccion de la rueda de morro -------------------------------------
    // La autoridad cae con la velocidad: a 5 km/h se gira casi en el sitio, a
    // 200 km/h un giro brusco volcaria el avion.
    const double auth = clampd(1.0 - V_prev / 55.0, 0.10, 1.0);
    // Amortiguador del tren de morro ("shimmy damper"). Sin el, el avion es
    // DIRECCIONALMENTE NEUTRO en tierra: la fuerza lateral de cada rueda es
    // proporcional a su carga vertical, y el centro de las cargas verticales
    // esta en el CG por definicion del equilibrio estatico, luego el momento
    // de guinada por deslizamiento puro es CERO para cualquier reparto de
    // tren. Nada devuelve el rumbo, y con 4 m/s de viento cruzado el avion
    // giraba 69 grados y se salia de la pista.
    double damp = 0.0;
    if (tel.on_ground) damp = clampd(-tel.r * 2.2, -0.6, 0.6);
    const double cmd = clampd(c.yaw + damp, -1.0, 1.0);
    steer = move_toward(steer, cmd * CFG.nose_steer_max * auth,
                        CFG.nose_steer_rate * dt);

    const Ctrl ctrl{fbw.elevator, fbw.aileron, fbw.rudder, c.flaps,
                    c.speedbrake, c.gear, c.brake_force(), steer};

    if (crashed) return;

    // --- Runge-Kutta 4 --------------------------------------------------------
    // Error global O(h^4): partir el paso por la mitad divide el error entre
    // 16. Con Euler explicito, un oscilador GANARIA energia en cada paso.
    const State y0{pos, vel, quat, omega};

    auto advance = [](const State& s, const Deriv& d, double h) {
        return State{s.pos + h * d.dpos,
                     s.vel + h * d.acc,
                     Quat{s.quat.w + h * d.dquat.w, s.quat.x + h * d.dquat.x,
                          s.quat.y + h * d.dquat.y, s.quat.z + h * d.dquat.z},
                     s.omega + h * d.domega};
    };

    // Solo la PRIMERA evaluacion graba telemetria: es la del estado real.
    // Grabar en las cuatro dejaria en pantalla el estado hipotetico de k4.
    const Deriv k1 = derivatives(y0, ctrl, true);
    const Deriv k2 = derivatives(advance(y0, k1, 0.5 * dt), ctrl, false);
    const Deriv k3 = derivatives(advance(y0, k2, 0.5 * dt), ctrl, false);
    const Deriv k4 = derivatives(advance(y0, k3, dt), ctrl, false);

    const double h6 = dt / 6.0;
    pos = y0.pos + h6 * (k1.dpos + 2.0 * k2.dpos + 2.0 * k3.dpos + k4.dpos);
    vel = y0.vel + h6 * (k1.acc + 2.0 * k2.acc + 2.0 * k3.acc + k4.acc);
    quat = Quat{
        y0.quat.w + h6 * (k1.dquat.w + 2.0*k2.dquat.w + 2.0*k3.dquat.w + k4.dquat.w),
        y0.quat.x + h6 * (k1.dquat.x + 2.0*k2.dquat.x + 2.0*k3.dquat.x + k4.dquat.x),
        y0.quat.y + h6 * (k1.dquat.y + 2.0*k2.dquat.y + 2.0*k3.dquat.y + k4.dquat.y),
        y0.quat.z + h6 * (k1.dquat.z + 2.0*k2.dquat.z + 2.0*k3.dquat.z + k4.dquat.z)};
    omega = y0.omega + h6 * (k1.domega + 2.0 * k2.domega + 2.0 * k3.domega
                             + k4.domega);

    // En coma flotante el cuaternion deja de ser unitario tras miles de
    // pasos, y eso deformaria el avion. Una raiz por paso lo resuelve.
    quat = quat_normalize(quat);

    // Saturaciones de seguridad NUMERICA, no fisica: 12 rad/s son 690 gr/s,
    // tres veces la razon maxima. Estan para que un caso patologico degrade
    // el simulador en vez de propagar NaN por todo el estado.
    omega.x = clampd(omega.x, -12.0, 12.0);
    omega.y = clampd(omega.y, -12.0, 12.0);
    omega.z = clampd(omega.z, -12.0, 12.0);
    vel.x = clampd(vel.x, -900.0, 900.0);
    vel.y = clampd(vel.y, -900.0, 900.0);
    vel.z = clampd(vel.z, -900.0, 900.0);

    t += dt;
    post(dt, c);
}

// --------------------------------------------------------------------------
void FlightDynamics::reset(bool in_air) {
    crashed = false;
    crash_reason.clear();
    g_exposure_ = 0.0;
    g_neg_exposure_ = 0.0;
    fuel = CFG.fuel_capacity * 0.8;
    omega = Vec3{0.0};
    steer = 0.0;
    t = 0.0;
    prop.spool = 0.0;
    prop.ab_spool = 0.0;
    prop.failed[0] = prop.failed[1] = false;
    thermal.skin_temp = 288.15;
    if (in_air) {
        // Mar abierto, 20 km al sur del portaaviones: lejos de las baterias
        // SAM y de la patrulla enemiga, para tener tiempo de mirar el HUD y
        // subir el gas antes de que empiece el combate.
        pos = Vec3{-20000.0, 1200.0, -2600.0};
        quat = Quat{1.0, 0.0, 0.0, 0.0};
        vel = Vec3{220.0, 0.0, 0.0};
        prop.spool = 0.6;
    } else {
        // En la cubierta del portaaviones, no en el mar
        const double h = env_.terrain.deck_height(40.0, 0.0);
        pos = Vec3{40.0, 0.0, -(h + CFG.gear_static_height)};
        quat = Quat{1.0, 0.0, 0.0, 0.0};
        vel = Vec3{0.0};
    }
}

// Rellena la telemetria SIN avanzar el tiempo.
//
// Hace falta tras un reset: la ley de mando consume la telemetria del paso
// anterior, y si esa telemetria es la de otra situacion (por ejemplo, parado
// en pista con presion dinamica nula) el fly-by-wire divide por una q
// ridicula, saca deflexion al tope y pega un tiron que rompe el avion en el
// primer segundo.
void FlightDynamics::prime(const Controls& c, ThrustVectoring& tvc) {
    const AtmoState atm = env_.atmo(-pos.z);
    const double V = glm::length(vel);
    wind_ned_ = env_.air_velocity(pos, 0.0, std::max(V, 1.0));
    prop.update(1e-3, c.throttle, c.afterburner, atm, V / atm.a);
    tvc_ = &tvc;
    const Ctrl ctrl{0.0, 0.0, 0.0, c.flaps, c.speedbrake, c.gear,
                    c.brake_force(), 0.0};
    derivatives(State{pos, vel, quat, omega}, ctrl, true);
    post(1e-3, c);
    // El chequeo de colision no debe dispararse por un estado inicial
    crashed = false;
    crash_reason.clear();
    tel.crashed = false;
    tel.crash_reason.clear();
}

}  // namespace su57
