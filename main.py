#!/usr/bin/env python3
"""Su-57 · Simulador de dinamica de vuelo.

Uso:
    python3 main.py                 arranca con el aparato por defecto
    python3 main.py --vehiculo su57 elige aparato del registro
    python3 main.py --lista         lista los aparatos disponibles
"""

import argparse
import sys

from su57 import vehicles


def main():
    ap = argparse.ArgumentParser(description="Simulador de dinamica de vuelo")
    ap.add_argument("--vehiculo", default=vehicles.DEFAULT,
                    help="clave del aparato (ver --lista)")
    ap.add_argument("--lista", action="store_true",
                    help="lista los aparatos disponibles y sale")
    ap.add_argument("--ancho", type=int, default=1600)
    ap.add_argument("--alto", type=int, default=940)
    args = ap.parse_args()

    if args.lista:
        for key in vehicles.available():
            p = vehicles.get(key)
            print(f"  {key:12s} {p.name} {p.designation}")
        return 0

    from su57.app.app import App
    return App(args.ancho, args.alto, args.vehiculo).run()


if __name__ == "__main__":
    sys.exit(main())
