#!/usr/bin/env python3
"""Compara la fisica de C++ contra la de Python, paso a paso.

Esta es la prueba que justifica toda la migracion. No basta con que el
programa en C++ vuele: tiene que volar EL MISMO vuelo, con los mismos
numeros, o habremos cambiado de idioma y de modelo a la vez sin darnos
cuenta de cual de las dos cosas rompio algo.

Como funciona:

  1. Se lanza el binario en modo por lotes, que integra a 240 Hz exactos y
     escribe un registro binario de tamano fijo.
  2. Se conduce el modelo de Python con el MISMO estado inicial, el mismo
     paso y los mismos mandos, sin ventana ni dibujo.
  3. Se comparan las trayectorias.

Uso:
    python3 raylib/tools/validar.py [--segundos 20] [--tolerancia 0.1]
"""

import argparse
import os
import subprocess
import sys
import tempfile

import numpy as np

RAIZ = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
# Se anade `Su57/pygame`, no `Su57`: la carpeta del simulador viejo se llama
# igual que la biblioteca pygame, y poner la raiz en el path la convertiria
# en un paquete de espacio de nombres que taparia a la biblioteca de verdad.
sys.path.insert(0, os.path.join(RAIZ, 'pygame'))

from src.control.fbw import FlyByWire, ThrustVectoring   # noqa: E402
from src.core.dynamics import Controls, FlightDynamics   # noqa: E402
from src.core.environment import Environment             # noqa: E402

SIM_DT = 1.0 / 240.0

# Debe coincidir con FlightRecord de raylib/src/core/logging.hpp. Si el
# static_assert de alli cambia de tamano, este dtype tiene que cambiar con el.
DTYPE = np.dtype([
    ('t', '<f8'),
    ('pos_n', '<f8'), ('pos_e', '<f8'), ('pos_d', '<f8'),
    ('vel_u', '<f8'), ('vel_v', '<f8'), ('vel_w', '<f8'),
    ('qw', '<f8'), ('qx', '<f8'), ('qy', '<f8'), ('qz', '<f8'),
    ('p', '<f8'), ('q', '<f8'), ('r', '<f8'),
    ('alpha', '<f8'), ('beta', '<f8'),
    ('tas', '<f8'), ('cas', '<f8'), ('mach', '<f8'),
    ('altitude', '<f8'), ('agl', '<f8'), ('vs', '<f8'),
    ('roll', '<f8'), ('pitch', '<f8'), ('yaw', '<f8'),
    ('nx', '<f8'), ('ny', '<f8'), ('nz', '<f8'),
    ('lift', '<f8'), ('drag', '<f8'), ('thrust', '<f8'),
    ('mass', '<f8'), ('fuel', '<f8'),
    ('elevator', '<f8'), ('aileron', '<f8'), ('rudder', '<f8'),
    ('flags', '<u4'), ('_pad', '<u4'),
])
assert DTYPE.itemsize == 37 * 8, DTYPE.itemsize


def correr_python(segundos, on_runway):
    """Mismo arranque que Simulator::start() del C++."""
    env = Environment()
    env.set_weather(0)                      # cielo despejado, aire en calma
    dyn = FlightDynamics(env)
    fbw = FlyByWire()
    tvc = ThrustVectoring()
    c = Controls()

    dyn.reset(not on_runway)
    fbw.reset()
    tvc.reset()
    c.pitch = c.roll = c.yaw = 0.0
    if on_runway:
        c.gear, c.flaps, c.throttle = 1.0, 1.0, 0.0
    else:
        c.gear, c.flaps, c.throttle = 0.0, 0.0, 0.65
    dyn.prime(c, tvc)

    filas = []
    while dyn.t < segundos and not dyn.crashed:
        # Python pasa la telemetria entera; C++ pasa un ControlState, que es
        # el mismo subconjunto de campos con otro nombre.
        fbw.update(SIM_DT, c.pitch, c.roll, c.yaw, dyn.tel,
                   on_ground=dyn.tel.on_ground)
        dyn.step(SIM_DT, c, fbw, tvc)
        t = dyn.tel
        filas.append((dyn.t, dyn.pos[0], dyn.pos[1], dyn.pos[2],
                      dyn.vel[0], dyn.vel[1], dyn.vel[2],
                      t.alpha, t.beta, t.tas, t.altitude, t.nz,
                      fbw.elevator, fbw.aileron, fbw.rudder))
    return np.array(filas)


# Columnas comparadas: (nombre en el binario, indice en la tabla de Python,
# etiqueta, escala de presentacion). Se eligen las que resumen el estado
# completo; si estas coinciden, las demas no pueden no coincidir.
COLUMNAS = [
    ('pos_n',    1, 'pos_n [m]',    1.0),
    ('pos_e',    2, 'pos_e [m]',    1.0),
    ('pos_d',    3, 'pos_d [m]',    1.0),
    ('vel_u',    4, 'vel_u [m/s]',  1.0),
    ('vel_v',    5, 'vel_v [m/s]',  1.0),
    ('vel_w',    6, 'vel_w [m/s]',  1.0),
    ('alpha',    7, 'alpha [gr]',   180.0 / np.pi),
    ('beta',     8, 'beta [gr]',    180.0 / np.pi),
    ('tas',      9, 'tas [m/s]',    1.0),
    ('altitude', 10, 'altitud [m]', 1.0),
    ('nz',       11, 'nz [g]',      1.0),
    ('elevator', 12, 'estabilizador', 1.0),
    ('aileron',  13, 'alerones',    1.0),
    ('rudder',   14, 'timones',     1.0),
]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--segundos', type=float, default=20.0)
    ap.add_argument('--tolerancia', type=float, default=0.1,
                    help='discrepancia relativa maxima admitida, en %%')
    ap.add_argument('--pista', action='store_true')
    ap.add_argument('--binario',
                    default=os.path.join(RAIZ, 'raylib', 'build', 'su57-sim'))
    args = ap.parse_args()

    if not os.path.exists(args.binario):
        sys.exit('no existe %s · compila primero con cmake --build build'
                 % args.binario)

    with tempfile.NamedTemporaryFile(suffix='.bin', delete=False) as f:
        ruta = f.name
    try:
        cmd = [args.binario, '--log', ruta, '--segundos', str(args.segundos),
               '--decimacion', '1']
        if args.pista:
            cmd.append('--pista')
        print('· C++  :', ' '.join(cmd))
        subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL)
        cpp = np.fromfile(ruta, dtype=DTYPE)
    finally:
        os.unlink(ruta)

    print('· Python: integrando %.1f s a %.0f Hz...'
          % (args.segundos, 1.0 / SIM_DT))
    py = correr_python(args.segundos, args.pista)

    n = min(len(cpp), len(py))
    print('· pasos: C++ %d, Python %d, comparados %d\n' % (len(cpp), len(py), n))
    if n == 0:
        sys.exit('no hay datos que comparar')

    # Se compara el ULTIMO paso, no el primero: los errores de integracion se
    # acumulan, asi que si el final coincide, todo el camino coincidio.
    print('  %-16s %14s %14s %13s' % ('variable', 'C++', 'Python', 'diferencia'))
    print('  ' + '-' * 60)
    peor = 0.0
    peor_nombre = ''
    for campo, idx, etiqueta, escala in COLUMNAS:
        a = cpp[campo][n - 1] * escala
        b = py[n - 1, idx] * escala
        # Relativa al recorrido de la variable, no a su valor: una variable
        # que pasa por cero daria un error relativo infinito sin culpa alguna.
        rango = max(np.ptp(py[:n, idx] * escala), 1e-9)
        rel = abs(a - b) / rango * 100.0
        if rel > peor:
            peor, peor_nombre = rel, etiqueta
        print('  %-16s %14.5f %14.5f %10.3e %%' % (etiqueta, a, b, rel))

    # Y ademas la discrepancia maxima a lo largo de TODA la trayectoria: el
    # ultimo paso podria coincidir por casualidad tras separarse y volver.
    print()
    peor_cam = 0.0
    peor_cam_nombre = ''
    for campo, idx, etiqueta, escala in COLUMNAS:
        a = cpp[campo][:n] * escala
        b = py[:n, idx] * escala
        rango = max(np.ptp(b), 1e-9)
        rel = float(np.max(np.abs(a - b)) / rango * 100.0)
        if rel > peor_cam:
            peor_cam, peor_cam_nombre = rel, etiqueta
    print('  peor discrepancia al final       : %.3e %%  (%s)'
          % (peor, peor_nombre))
    print('  peor discrepancia de la travesia : %.3e %%  (%s)'
          % (peor_cam, peor_cam_nombre))
    print()

    if peor_cam <= args.tolerancia:
        print('  VALIDACION SUPERADA · por debajo del %.2f %% exigido'
              % args.tolerancia)
        return 0
    print('  VALIDACION FALLIDA · %.4f %% supera el %.2f %% exigido'
          % (peor_cam, args.tolerancia))
    return 1


if __name__ == '__main__':
    sys.exit(main())
