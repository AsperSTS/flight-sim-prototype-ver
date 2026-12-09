#include "vehicles/su57_aero.hpp"

#include <algorithm>
#include <array>

namespace su57 {
namespace {

// Tabla de arrastre de onda: la resistencia que aparece al formarse ondas de
// choque. Sube muchisimo cerca de Mach 1 ("barrera del sonido") y luego baja.
// No es una pared fisica: es una joroba de resistencia que hay que cruzar.
constexpr std::array<double, 9> WAVE_M =
    {0.0, 0.80, 0.90, 0.98, 1.05, 1.20, 1.50, 2.00, 2.60};
constexpr std::array<double, 9> WAVE_CD =
    {0.0, 0.0, 0.005, 0.019, 0.028, 0.026, 0.021, 0.017, 0.015};

// Equivalente a np.interp: interpolacion lineal con extremos planos.
double interp(double x, const std::array<double, 9>& xs,
              const std::array<double, 9>& ys) {
    if (x <= xs.front()) return ys.front();
    if (x >= xs.back()) return ys.back();
    for (std::size_t i = 1; i < xs.size(); ++i) {
        if (x <= xs[i]) {
            const double t = (x - xs[i - 1]) / (xs[i] - xs[i - 1]);
            return ys[i - 1] + t * (ys[i] - ys[i - 1]);
        }
    }
    return ys.back();
}

}  // namespace

// ==========================================================================
// Pendiente de sustentacion corregida por compresibilidad (formula DATCOM
// para ala en flecha de bajo alargamiento). Vale en subsonico y supersonico.
double Aerodynamics::lift_curve_slope(double mach) const {
    const double AR = CFG.aspect_ratio;
    const double m2 = mach * mach;
    double beta2;
    if (mach < 0.95) {
        beta2 = std::max(1.0 - m2, 0.05);
    } else if (mach < 1.05) {
        // Region transonica: la teoria lineal falla. Acotar es reconocer el
        // limite del modelo en vez de propagar un infinito.
        beta2 = 0.05;
    } else {
        beta2 = m2 - 1.0;
    }
    const double tan_sweep = std::tan(CFG.sweep_le);
    const double k = 0.97;   // relacion pendiente 2D / 2*pi
    const double rad = (AR * AR * beta2 / (k * k))
                       * (1.0 + tan_sweep * tan_sweep / beta2) + 4.0;
    return 2.0 * M_PI * AR / (2.0 + std::sqrt(rad));
}

// CL(alfa) con sustentacion de vortice (analogia de Polhamus).
//
// Un ala delta con extensiones de raiz no entra en perdida a 15 grados como
// un ala recta: el borde de ataque afilado desprende un VORTICE estable que
// succiona el extrados hasta 35-40 grados. Por eso es posible la cobra.
//
//   CL = Kp*sin(a)cos^2(a)  +  Kv*sin^2(a)cos(a)
//        \__ flujo adherido __/  \___ vortice ___/
LiftResult Aerodynamics::lift_coefficient(double alpha, double mach) const {
    const double Kp = lift_curve_slope(mach);
    // La contribucion de vortice se debilita en supersonico: el vortice se
    // rompe cuando el borde de ataque pasa a ser supersonico.
    const double Kv = Kp * 0.92 * clampd(1.35 - 0.45 * mach, 0.15, 1.0);

    const double sa = std::sin(alpha), ca = std::cos(alpha);
    double cl_att = Kp * sa * ca * ca;
    double cl_vor = Kv * sa * std::fabs(sa) * ca;

    // Rotura del vortice: mas alla de ~38 grados estalla y la sustentacion
    // se derrumba. Se usa una gaussiana y no un corte brusco porque el
    // fenomeno real es progresivo y una discontinuidad en la derivada haria
    // sufrir al integrador.
    const double burst_a = (mach < 0.6 ? 38.0 : 30.0) * D2R;
    bool stalled = std::fabs(alpha) > burst_a;
    if (stalled) {
        const double excess = (std::fabs(alpha) - burst_a) / (18.0 * D2R);
        cl_vor *= std::exp(-2.2 * excess * excess);
        cl_att *= std::exp(-0.9 * excess * excess);
    }
    return LiftResult{cl_att + cl_vor, Kp, stalled};
}

// Descompone el arrastre en sus cuatro mecanismos fisicos, porque cada uno
// se combate de forma distinta.
DragResult Aerodynamics::drag_coefficient(double cl, double alpha, double mach,
                                          double beta, double ground_factor,
                                          double speedbrake, double gear,
                                          double flaps) const {
    // 1) Parasito: friccion de piel + presion de forma
    double cd_para = cd0_clean;
    cd_para += 0.021 * gear;        // el tren MAS que dobla la parasita
    cd_para += 0.055 * speedbrake;
    cd_para += 0.012 * flaps;

    // 2) Inducido: el precio inevitable de sustentar. Va con CL^2, asi que
    //    tirar de 4 G multiplica esta componente por 16.
    const double cdi_attached =
        cl * cl / (M_PI * CFG.aspect_ratio * oswald);
    // El vortice no recupera succion de borde de ataque, asi que inclina el
    // vector fuerza hacia atras: la sustentacion de vortice es cara.
    const double cdi_vortex =
        0.42 * std::fabs(cl) * std::fabs(std::sin(alpha))
        * std::fabs(std::tan(clampd(alpha, -1.2, 1.2)));
    const double cd_ind = (cdi_attached + cdi_vortex) * ground_factor;

    // 3) Onda de choque
    const double cd_wave = interp(mach, WAVE_M, WAVE_CD);

    // 4) Derrape: volar de lado es poner una pared al viento
    const double cd_beta = 1.35 * beta * beta;

    return DragResult{cd_para + cd_ind + cd_wave + cd_beta,
                      cd_para, cd_ind, cd_wave};
}

// Momento de cabeceo alrededor del centro de gravedad.
double Aerodynamics::pitching_moment(double alpha, double mach, double cl,
                                     double q_hat, double de,
                                     double flaps) const {
    // Estabilidad estatica: Cm_alpha = CL_alpha * margen estatico
    double cm = Cm0 + cl * static_margin;

    // "Tuck under" supersonico: al pasar Mach 1 el centro de presiones
    // retrocede ~10 % de la cuerda y el morro tiende a bajar solo. Efecto
    // real e historicamente peligroso.
    if (mach > 0.92) {
        const double shift = 0.10 * clampd((mach - 0.92) / 0.35, 0.0, 1.0);
        cm -= cl * shift;
    }

    // Inestabilidad de cabeceo a alfa alta (pitch-up del ala en flecha)
    if (std::fabs(alpha) > 25.0 * D2R) {
        const double d = std::fabs(alpha) - 25.0 * D2R;
        cm += 0.22 * std::copysign(d * d, alpha);
    }

    cm += Cmq * q_hat;    // amortiguamiento aerodinamico
    cm += Cm_de * de;     // estabilizadores
    cm -= 0.05 * flaps;
    return cm;
}

// Momentos laterales.
//
// NOTA SOBRE DERRAPE GRANDE. Las derivadas laterales son *derivadas*: valen
// alrededor de beta = 0 y hasta unos 15-20 grados. Mas alla el flujo se
// desprende y el momento deja de crecer.
//
// Usar la formula lineal fuera de rango produce disparates. El caso que lo
// destapo: un avion PARADO en pista con 4 m/s de viento cruzado tiene
// beta = 73 grados (casi toda su velocidad relativa es viento), y el modelo
// lineal lo hacia girar 105 grados y salirse de la pista.
LateralResult Aerodynamics::lateral_moments(double beta, double p_hat,
                                            double r_hat, double da, double dr,
                                            double alpha, double mach) const {
    const double sb = std::sin(beta);
    // Decaimiento por desprendimiento: 1 a beta=0, ~0.5 a 45 grados
    const double stall_beta = 1.0 / (1.0 + 2.4 * sb * sb);

    // A alfa alta las derivas quedan a la sombra del fuselaje y pierden
    // eficacia: es la causa clasica de la barrena.
    const double a_ratio = std::fabs(alpha) / (45.0 * D2R);
    const double fin_eff = clampd(1.0 - 0.85 * a_ratio * a_ratio, 0.12, 1.0);

    double comp;
    const double m_sub = std::min(mach, 0.95);
    comp = clampd(1.0 / std::sqrt(std::fabs(1.0 - m_sub * m_sub)), 1.0, 2.2);
    if (mach > 1.05) {
        comp = clampd(2.0 / std::sqrt(mach * mach - 1.0), 0.4, 2.2);
    }

    const double Cl =
        Clbeta * sb * stall_beta * comp
        + Clp * p_hat
        + Clr * r_hat
        + Cl_da * da * clampd(1.0 - 0.5 * std::fabs(alpha) / (40.0 * D2R),
                              0.3, 1.0)
        + Cl_dr * dr * fin_eff;

    const double Cn =
        Cnbeta * sb * stall_beta * fin_eff * comp
        + Cnr * r_hat * fin_eff
        + Cnp * p_hat
        + Cn_dr * dr * fin_eff
        + Cn_da * da;

    const double CY = Cybeta * sb * fin_eff + 0.14 * dr * fin_eff;
    return LateralResult{Cl, Cn, CY};
}

// ==========================================================================
double Propulsion::update(double dt, double throttle, bool afterburner,
                          const AtmoState& atm, double mach) {
    // Inercia del motor: no responde al instante, tiene "spool-up".
    // La forma exponencial es la solucion EXACTA del sistema de primer orden
    // para cualquier dt y es incondicionalmente estable; la version lineal
    // dt/tau diverge si dt > 2 tau. Cuesta lo mismo escribir la buena.
    const double tau = arcade_mode ? 0.45 : CFG.spool_time;
    spool += (throttle - spool) * (1.0 - std::exp(-dt / tau));
    const double ab_target = (afterburner && throttle > 0.9) ? 1.0 : 0.0;
    const double ab_tau = arcade_mode ? 0.28 : 1.1;
    ab_spool += (ab_target - ab_spool) * (1.0 - std::exp(-dt / ab_tau));

    // Lapso con altitud: el empuje escala casi con la densidad. El exponente
    // 0.85 (y no 1.0) recoge que la caida de temperatura mejora el ciclo.
    const double sigma = clampd(atm.rho / 1.225, 1e-4, 1.4);
    const double alt_factor = std::pow(sigma, arcade_mode ? 0.72 : 0.85);

    // Efecto ram: al volar rapido la propia velocidad comprime el aire en la
    // toma. A Mach 2 la toma comprime casi 8 veces antes del compresor, y por
    // eso hay MAS empuje a Mach 1.8 que parado.
    double ram = 1.0 + 0.44 * std::pow(mach, 1.55);
    const double mach_choke = arcade_mode ? 2.55 : 2.1;
    if (mach > mach_choke) {
        ram *= std::exp(-2.5 * (mach - mach_choke));
    }

    const double thrust_scale = arcade_mode ? 1.45 : 1.0;
    const double mil = CFG.thrust_mil * thrust_scale * alt_factor * ram;
    const double ab_extra =
        (CFG.thrust_ab - CFG.thrust_mil) * thrust_scale * std::pow(sigma, 0.75) * ram;

    int n_ok = 0;
    for (bool f : failed) if (!f) ++n_ok;
    const double core = clampd(spool / 0.85, 0.0, 1.0);
    const double per_engine = mil * (0.05 + 0.95 * core) + ab_extra * ab_spool;
    thrust = per_engine * static_cast<double>(n_ok);

    // Consumo (en Arcade dura ~5.5x mas para volar con AB sin preocuparse)
    const double sfc = (CFG.tsfc_mil + (CFG.tsfc_ab - CFG.tsfc_mil) * ab_spool)
                       * (arcade_mode ? 0.18 : 1.0);
    fuel_flow = thrust * sfc * (0.85 + 0.15 * mach);

    // Temperatura de gases: el indicador de salud del motor
    const double egt_target = 320.0 + 900.0 * core + 620.0 * ab_spool
                              + 0.35 * (atm.T - 288.0);
    egt += (egt_target - egt) * (1.0 - std::exp(-dt / 3.0));
    return thrust;
}

// ==========================================================================
// Calentamiento cinetico de la piel del morro.
//
// A Mach 2 el aire frenado alcanza ~390 K. La piel se calienta por conveccion
// y se enfria por radiacion. Ese equilibrio es lo que limita la velocidad
// maxima sostenida de un avion: NO el empuje.
void ThermalModel::update(double dt, const AtmoState& atm, double mach,
                          double tas) {
    stagnation = stagnation_temperature(atm.T, mach);
    recovery = recovery_temperature(atm.T, mach);

    // Conveccion por correlacion de placa plana turbulenta:
    //   h ~ 0.0296 * Re^0.8 * Pr^(1/3) * k / L
    double h_conv;
    if (tas > 5.0) {
        const double Re = atm.rho * tas * 3.0 / std::max(atm.mu, 1e-7);
        const double k_air = 0.0241 * std::pow(atm.T / 273.15, 0.9);
        const double nu = 0.0296 * std::pow(Re, 0.8)
                          * std::pow(0.71, 1.0 / 3.0);
        h_conv = clampd(nu * k_air / 3.0, 5.0, 4000.0);
    } else {
        h_conv = 8.0;
    }

    const double q_conv = h_conv * area * (recovery - skin_temp);
    // La radiacion va con T^4 (Stefan-Boltzmann): se dispara al calentarse y
    // es lo que acaba fijando el equilibrio.
    const double t_amb = std::max(atm.T, 100.0);
    const double q_rad = emissivity * SIGMA_SB * area
                         * (skin_temp * skin_temp * skin_temp * skin_temp
                            - t_amb * t_amb * t_amb * t_amb);
    heat_flux = q_conv - q_rad;
    const double dT = heat_flux / thermal_mass * dt;
    // Limitador de paso: el termino T^4 puede volverse inestable si dt es
    // grande y la piel esta muy lejos del equilibrio.
    skin_temp += clampd(dT, -60.0 * dt, 60.0 * dt);
    skin_temp = clampd(skin_temp, 150.0, 1400.0);
}

}  // namespace su57
