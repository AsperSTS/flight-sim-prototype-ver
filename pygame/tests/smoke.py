"""Comprobaciones de cordura de la fisica, sin ventana.

No pretende validar el modelo contra datos reales: verifica que el avion
hace lo que la fisica obliga (vuela recto, se estabiliza, vira, no explota
numericamente) y que la envolvente responde.
"""

import math
import os
import sys

os.environ.setdefault("SDL_VIDEODRIVER", "dummy")
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

import numpy as np

from src.core.dynamics import Controls, FlightDynamics
from src.core.environment import Environment
from src.control.fbw import FlyByWire, ThrustVectoring

DT = 1.0 / 240.0
FAILED = []


def check(name, cond, detail=""):
    tag = "OK  " if cond else "FALLA"
    print(f"  [{tag}] {name}{('  ->  ' + detail) if detail else ''}")
    if not cond:
        FAILED.append(name)


def build(wind=False):
    env = Environment()
    if not wind:
        env.set_weather(0)          # aire en calma
    dyn = FlightDynamics(env)
    dyn.reset(in_air=True)
    return env, dyn, FlyByWire(), ThrustVectoring()


def fly(dyn, fbw, tvc, ctrl, seconds, hook=None):
    n = int(seconds / DT)
    for i in range(n):
        fbw.update(DT, ctrl.pitch, ctrl.roll, ctrl.yaw, dyn.tel,
                   on_ground=dyn.tel.on_ground)
        dyn.step(DT, ctrl, fbw, tvc)
        if hook:
            hook(i, dyn)
        if dyn.crashed:
            break
    return dyn.tel


# ---------------------------------------------------------------------------
def test_trim():
    """Vuelo recto y nivelado: debe mantenerse sin que nadie toque nada."""
    print("\n1. Vuelo estabilizado (FBW manteniendo 1 g)")
    env, dyn, fbw, tvc = build()
    c = Controls(throttle=0.72, gear=0.0)
    t = fly(dyn, fbw, tvc, c, 25.0)
    check("no se ha estrellado", not dyn.crashed, dyn.crash_reason)
    check("nz cerca de 1 g", 0.85 < t.nz < 1.15, f"nz={t.nz:.3f}")
    check("cabeceo acotado", abs(math.degrees(t.pitch)) < 15,
          f"pitch={math.degrees(t.pitch):+.1f} gr")
    # El arranque en el aire es a 2 600 m sobre el mar, encarado a la costa
    check("altitud conservada", abs(t.altitude - 2600) < 400,
          f"h={t.altitude:.0f} m")
    check("alfa razonable", 0 < math.degrees(t.alpha) < 12,
          f"alfa={math.degrees(t.alpha):+.2f} gr")
    check("sin derrape", abs(math.degrees(t.beta)) < 1.5,
          f"beta={math.degrees(t.beta):+.2f} gr")
    check("sustentacion ~ peso", abs(t.lift - t.weight) / t.weight < 0.25,
          f"L={t.lift/1000:.0f} kN  W={t.weight/1000:.0f} kN")
    return dyn


def test_turn():
    """Viraje nivelado a 60 grados: debe cumplir n = 1/cos(alabeo).

    Es la identidad mas limpia de toda la mecanica del vuelo. Si sale, el
    reparto de fuerzas (sustentacion, peso, centripeta) es correcto.
    """
    print("\n2. Viraje nivelado y relacion centripeta")
    env, dyn, fbw, tvc = build()
    c = Controls(throttle=0.95, gear=0.0)
    fly(dyn, fbw, tvc, c, 8.0)

    # Alabear hasta 60 grados y ahi parar: el FBW compensa el viraje solo
    target = math.radians(60.0)
    for _ in range(int(14.0 / DT)):
        err = target - dyn.tel.roll
        c.roll = max(-1.0, min(1.0, err * 3.0))
        fbw.update(DT, c.pitch, c.roll, c.yaw, dyn.tel, on_ground=dyn.tel.on_ground)
        dyn.step(DT, c, fbw, tvc)
    c.roll = 0.0
    t = fly(dyn, fbw, tvc, c, 8.0)      # dejar que se asiente

    bank = abs(math.degrees(t.roll))
    check("mantiene 60 gr de alabeo", 48 < bank < 72, f"alabeo={bank:.1f} gr")
    check("hay fuerza centripeta", t.centripetal > 1e5,
          f"Fc={t.centripetal/1000:.0f} kN")
    check("radio de viraje plausible", 500 < t.turn_radius < 20000,
          f"R={t.turn_radius:.0f} m")
    # n = 1/cos(phi): la identidad exacta del viraje nivelado
    n_theory = 1.0 / max(math.cos(t.roll), 0.05)
    check("n concuerda con 1/cos(alabeo) (+-20%)",
          abs(t.nz - n_theory) / n_theory < 0.20,
          f"nz={t.nz:.2f}  teorico={n_theory:.2f}")
    # R = v^2 / (g tan phi)
    r_theory = t.tas ** 2 / (9.80665 * max(abs(math.tan(t.roll)), 0.02))
    check("R concuerda con v^2/(g tan phi) (+-30%)",
          abs(t.turn_radius - r_theory) / r_theory < 0.30,
          f"R={t.turn_radius:.0f}  teorico={r_theory:.0f}")
    check("viraje coordinado (bola centrada)", abs(math.degrees(t.beta)) < 4,
          f"beta={math.degrees(t.beta):+.2f} gr")
    check("altitud casi mantenida", abs(t.vs) < 40, f"vs={t.vs:+.1f} m/s")


def test_stall():
    """Perdida: al frenar sin gas hay que perder sustentacion y caer."""
    print("\n3. Entrada en perdida")
    env, dyn, fbw, tvc = build()
    fbw.enabled = False            # sin limitador de alfa
    c = Controls(throttle=0.0, gear=0.0)
    c.pitch = 0.45
    seen_stall = [False]

    def hook(i, d):
        if d.tel.stalled:
            seen_stall[0] = True
    t = fly(dyn, fbw, tvc, c, 30.0, hook)
    check("ha entrado en perdida", seen_stall[0] or t.stalled,
          f"alfa max alcanzado={math.degrees(t.alpha):.1f} gr")
    check("pierde altura", t.vs < 0 or dyn.crashed, f"vs={t.vs:.1f} m/s")


def test_alpha_limiter():
    """Con FBW conectado el limitador no debe dejar pasar del limite."""
    print("\n4. Limitador de alfa del fly-by-wire")
    env, dyn, fbw, tvc = build()
    c = Controls(throttle=1.0, afterburner=True, gear=0.0)
    c.pitch = 1.0
    peak = [0.0]

    def hook(i, d):
        peak[0] = max(peak[0], d.tel.alpha)
    fly(dyn, fbw, tvc, c, 14.0, hook)
    lim = math.degrees(fbw.alpha_limit)
    check(f"alfa por debajo de {lim:.0f}+3 gr",
          math.degrees(peak[0]) < lim + 3.0,
          f"alfa pico={math.degrees(peak[0]):.1f} gr")


def test_g_limiter():
    print("\n5. Limitador de factor de carga")
    env, dyn, fbw, tvc = build()
    c = Controls(throttle=1.0, afterburner=True, gear=0.0)
    dyn.vel = np.array([280.0, 0.0, 0.0])
    c.pitch = 1.0
    peak = [0.0]

    def hook(i, d):
        peak[0] = max(peak[0], d.tel.nz)
    fly(dyn, fbw, tvc, c, 12.0, hook)
    check("nz por debajo de 10.5 g", peak[0] < 10.5, f"nz pico={peak[0]:.2f} g")


def test_supersonic():
    """Con postcombustion debe superar Mach 1 y aparecer resistencia de onda.

    Se pilota con un autopiloto de altitud sencillo: sin el, el exceso de
    empuje se convierte en ascenso (que es justo lo que debe pasar) y el
    avion nunca aceleraria en horizontal.
    """
    print("\n6. Aceleracion transonica a 11 km")
    env, dyn, fbw, tvc = build()
    dyn.pos[2] = -11000.0
    dyn.vel = np.array([260.0, 0.0, 0.0])
    c = Controls(throttle=1.0, afterburner=True, gear=0.0)
    wave = [0.0]
    peak_m = [0.0]
    hot = [0.0]
    n = int(150.0 / DT)
    for i in range(n):
        t = dyn.tel
        # Autopiloto: mantiene 11 000 m corrigiendo por velocidad vertical
        err_h = (-dyn.pos[2]) - 11000.0
        c.pitch = max(-0.6, min(0.6, -(err_h * 0.0012 + t.vs * 0.05)))
        fbw.update(DT, c.pitch, c.roll, c.yaw, dyn.tel, on_ground=dyn.tel.on_ground)
        dyn.step(DT, c, fbw, tvc)
        wave[0] = max(wave[0], dyn.tel.CD_wave)
        peak_m[0] = max(peak_m[0], dyn.tel.mach)
        hot[0] = max(hot[0], dyn.tel.skin_temp - dyn.env.atmo(-dyn.pos[2]).T)
        if dyn.crashed:
            break
    t = dyn.tel
    check("supera Mach 1", peak_m[0] > 1.0, f"M max={peak_m[0]:.2f}")
    check("supera Mach 1.5", peak_m[0] > 1.5, f"M max={peak_m[0]:.2f}")
    check("aparece resistencia de onda", wave[0] > 0.005, f"CDw max={wave[0]:.4f}")
    check("la piel se calienta sobre el aire ambiente", hot[0] > 25,
          f"+{hot[0]:.0f} K sobre ambiente ({t.skin_temp-273.15:.0f} C)")
    check("se mantiene cerca de 11 km", abs(t.altitude - 11000) < 2500,
          f"h={t.altitude:.0f} m")


def test_ground():
    """El avion parado en pista no debe hundirse ni salir despedido."""
    print("\n7. Reposo en pista")
    env, dyn, fbw, tvc = build()
    dyn.reset(in_air=False)
    c = Controls(throttle=0.0, gear=1.0, brakes=1.0)
    t = fly(dyn, fbw, tvc, c, 12.0)
    check("sigue en el suelo", t.on_ground, "")
    check("no se ha estrellado", not dyn.crashed, dyn.crash_reason)
    check("velocidad casi nula", t.tas < 3.0, f"TAS={t.tas:.2f} m/s")
    # `deck_height` y no `height`: en reposo el avion esta sobre la cubierta
    # del portaaviones (20 m), no sobre el mar que hay debajo (-80 m).
    h_ref = env.terrain.deck_height(dyn.pos[0], dyn.pos[1])
    check("altitud estable sobre la cubierta", abs(t.altitude - h_ref) < 4.0,
          f"h-cubierta={t.altitude-h_ref:+.2f} m")
    check("el tren aguanta el peso",
          abs(t.gear_load - t.weight) / t.weight < 0.2,
          f"carga={t.gear_load/1000:.0f} kN  peso={t.weight/1000:.0f} kN")


def test_takeoff():
    print("\n8. Despegue completo desde la cubierta")
    env, dyn, fbw, tvc = build()
    dyn.reset(in_air=False)
    c = Controls(throttle=1.0, afterburner=True, gear=1.0, flaps=1.0)
    # Carrera hasta la velocidad de ROTACION, no durante un tiempo fijo.
    # La prueba se escribio para una pista en tierra: 14 s acelerando son
    # unos 950 m, y la cubierta del portaaviones mide 300. El avion caia por
    # la proa, se hundia en el mar sin chocar (el agua no era solida) y
    # salia volando. Pasaba gracias a ese bug.
    for _ in range(int(14.0 / DT)):
        fly(dyn, fbw, tvc, c, DT)
        if dyn.tel.tas > 72.0:
            break
    v_rot = dyn.tel.tas
    c.pitch = 0.42                       # rotacion
    t = fly(dyn, fbw, tvc, c, 16.0)
    check("ha despegado", not t.on_ground and t.agl > 25,
          f"AGL={t.agl:.0f} m  vs={t.vs:+.1f} m/s")
    check("velocidad de rotacion plausible", 55 < v_rot < 130,
          f"V rotacion={v_rot*1.94384:.0f} kt")
    check("no se ha estrellado", not dyn.crashed, dyn.crash_reason)


def test_numerics():
    """Maniobras violentas con viento: nada de NaN ni de valores absurdos."""
    print("\n9. Robustez numerica (entradas agresivas + turbulencia)")
    env, dyn, fbw, tvc = build(wind=True)
    env.set_weather(3)              # el peor caso
    c = Controls(throttle=1.0, afterburner=True, gear=0.0)
    rng = np.random.default_rng(7)
    bad = [False]

    def hook(i, d):
        if i % 60 == 0:
            c.pitch = float(rng.uniform(-1, 1))
            c.roll = float(rng.uniform(-1, 1))
            c.yaw = float(rng.uniform(-1, 1))
        arrs = [d.pos, d.vel, d.quat, d.omega]
        if any(not np.all(np.isfinite(a)) for a in arrs):
            bad[0] = True
    t = fly(dyn, fbw, tvc, c, 60.0, hook)
    check("sin NaN ni infinitos", not bad[0])
    check("cuaternion normalizado", abs(np.linalg.norm(dyn.quat) - 1) < 1e-6,
          f"|q|={np.linalg.norm(dyn.quat):.9f}")
    check("velocidad acotada", np.linalg.norm(dyn.vel) < 900)


def test_energy():
    """Sin gas ni resistencia el intercambio altura-velocidad se conserva.

    Es la prueba mas exigente del integrador: comprueba que RK4 no inventa
    ni destruye energia.
    """
    print("\n10. Conservacion de energia (motor y aire apagados)")
    env, dyn, fbw, tvc = build()
    dyn.prop.failed = [True, True]
    dyn.env.atmo(0).rho          # calienta la cache
    # Anula la aerodinamica dejando el aire sin densidad
    real = dyn.env.atmo

    class Vac:
        rho = 0.0; T = 288.15; p = 0.0; a = 340.0; mu = 1.8e-5

    dyn.env.atmo = lambda h: Vac()
    # Alto de sobra para que la parabola de 30 s no llegue al mar. Desde
    # 2600 m terminaba a -3 m, BAJO el agua: pasaba solo porque el agua no
    # era solida, y ahora el choque del ultimo paso contaminaba la medida.
    # Lo que se mide aqui es el integrador en vuelo libre, no un impacto.
    dyn.pos[2] = -8000.0
    dyn.vel = np.array([300.0, 0.0, -60.0])
    e0 = None
    err = [0.0]

    def hook(i, d):
        nonlocal e0
        v = float(np.linalg.norm(d.vel))
        e = 0.5 * v * v + 9.80665 * (-d.pos[2])
        if e0 is None:
            e0 = e
        else:
            err[0] = max(err[0], abs(e - e0) / e0)
    c = Controls(throttle=0.0, gear=0.0)
    fly(dyn, fbw, tvc, c, 30.0, hook)
    dyn.env.atmo = real
    check("energia conservada mejor que 0.5%", err[0] < 0.005,
          f"deriva max={err[0]*100:.4f} %")


# ---------------------------------------------------------------------------
if __name__ == "__main__":
    print("=" * 62)
    print("  Su-57 · comprobaciones de fisica")
    print("=" * 62)
    for fn in (test_trim, test_turn, test_stall, test_alpha_limiter,
               test_g_limiter, test_supersonic, test_ground, test_takeoff,
               test_numerics, test_energy):
        try:
            fn()
        except Exception as e:
            import traceback
            traceback.print_exc()
            FAILED.append(fn.__name__ + " (excepcion)")
    print("\n" + "=" * 62)
    if FAILED:
        print(f"  {len(FAILED)} comprobaciones fallidas:")
        for f in FAILED:
            print(f"    - {f}")
        sys.exit(1)
    print("  Todas las comprobaciones pasan.")
    sys.exit(0)
