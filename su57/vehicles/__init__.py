"""
Registro de vehiculos.

Cada vehiculo es un paquete de datos + modelos que la fisica generica de
`su57.core` consume sin saber de que aparato se trata. Para anadir un avion
nuevo (o un helicoptero) basta con:

  1. Crear un modulo en este paquete que exponga un objeto `PROFILE`
     de tipo `VehicleProfile`.
  2. Registrarlo aqui abajo en `_MODULES`.

Nada mas del programa necesita cambiar: el simulador pide el perfil al
registro y trabaja contra su interfaz.
"""

from dataclasses import dataclass, field
from typing import Callable, Dict, List, Optional


@dataclass
class VehicleProfile:
    """Todo lo que el simulador necesita saber de un aparato.

    Los cuatro modelos (`aero`, `prop`, `thermal`, `geometry`) son
    *fabricas*: se llaman sin argumentos y devuelven una instancia nueva.
    Asi cada vehiculo en vuelo tiene su propio estado de motor y termica,
    lo que hara falta cuando existan varios a la vez (IA, formaciones).
    """
    key: str                     # identificador corto, p.ej. "su57"
    name: str                    # nombre para mostrar
    designation: str = ""        # designacion OTAN / apodo
    kind: str = "fixed_wing"     # fixed_wing | rotary_wing
    config: object = None        # constantes fisicas y geometricas
    aero: Optional[Callable] = None
    prop: Optional[Callable] = None
    thermal: Optional[Callable] = None
    build_mesh: Optional[Callable] = None
    build_gear: Optional[Callable] = None
    control_law: Optional[Callable] = None   # fabrica de la ley de mando
    tvc: Optional[Callable] = None           # fabrica del empuje vectorial
    notes: List[str] = field(default_factory=list)


# --- Registro -------------------------------------------------------------
_MODULES = {
    "su57": "su57.vehicles.su57",
    # "comanche": "su57.vehicles.comanche",     <- futuro
    # "f16":      "su57.vehicles.f16",
}

_CACHE: Dict[str, VehicleProfile] = {}


def get(key: str) -> VehicleProfile:
    """Devuelve el perfil de un vehiculo, cargandolo la primera vez."""
    key = key.lower()
    if key in _CACHE:
        return _CACHE[key]
    if key not in _MODULES:
        raise KeyError(f"vehiculo desconocido: {key!r}. "
                       f"Disponibles: {sorted(_MODULES)}")
    import importlib
    mod = importlib.import_module(_MODULES[key])
    profile = getattr(mod, "PROFILE")
    _CACHE[key] = profile
    return profile


def available() -> List[str]:
    return sorted(_MODULES)


DEFAULT = "su57"
