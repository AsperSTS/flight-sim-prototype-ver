# Instrucciones para Claude Code — Continuación y Migración Completa a Raylib (C++)

**Contexto:** Estamos en medio de la migración de un simulador de vuelo de Python/Pygame a C++ con Raylib. La sesión anterior se interrumpió por límite de tokens antes de completar las mejoras visuales en Python (terreno suave, textura procedural, optimizaciones). Quedan pendientes tareas de pulido en Python que deben terminarse **antes** de proceder con la migración, pero la migración es el objetivo final y debe ser **completa y fiel**.

**Estructura actual del proyecto:**
- `pygame/`: código Python original (todo el simulador).
- `raylib/`: estructura base para el proyecto C++ (CMake, src/ con subcarpetas, etc.).
- El código Python está en `pygame/src/` con la siguiente organización:
  - `core/`: física y matemáticas (vecmath, atmosphere, dynamics, environment, world).
  - `control/`: fly-by-wire.
  - `vehicles/`: definición del Su-57 (config, aerodinámica, malla).
  - `view/`: renderizado, HUD, terreno, cielo, clima, unidades, etc.
  - `app/`: bucle principal, estados.
  - `combat/`: (en desarrollo, migrar también).
  - `sound/`: (en desarrollo).
- `docs/`: documentación (no migrar, pero copiar a la raíz).

---

## Parte 1: Tareas pendientes en Python (antes de migrar)

Debes **finalizar las mejoras visuales y de rendimiento** en el código Python, basándote en el estado actual del desarrollo. El usuario ha pedido:

- Eliminar los cubos gigantes (voxel) y sustituirlos por una **malla suave** (`terrain_mesh.py`) con textura procedural: color por cara basado en altura, pendiente, orientación y ruido, para que parezca realista sin usar bitmaps.
- Asegurar que el terreno tenga montañas, volcán, costa, río, bosque de pinos, portaaviones con textura y colores correctos.
- Optimizar el renderizado (por ejemplo, usar render scale o reducir polígonos lejanos).
- Mejorar la sensación de velocidad y fuerzas G (sacudida de cámara, líneas de velocidad).
- Corregir artefactos visuales (líneas en el horizonte al cabecear, falta de contraste, etc.).

**Instrucciones concretas:**
1. Revisa el estado del archivo `terrain_mesh.py` que se empezó a crear. Completa su implementación: debe generar una malla de quads suaves (no voxels) a partir de la altura del terreno (`world.py`), con normales por cara, y aplicar una función de textura que devuelva colores realistas (bioma, pendiente, ruido, orientación).
2. Sustituye el uso de `VoxelTerrain` por `TerrainMesh` en el renderizado (`view/render.py` y `app/sim.py`).
3. Optimiza el dibujo: si el render sigue siendo lento, implementa un factor de escala de render (ej. 0.5x) y escala la imagen final.
4. Ajusta la sensación de movimiento: añade un ligero desplazamiento de la cámara con la aceleración lateral y vertical, y líneas de velocidad en el HUD cuando la velocidad supere cierto umbral.
5. Prueba que el escenario se vea como se describe (costa, volcán, cordillera, río, pinos, portaviones) y que los colores sean variados y realistas.
6. Una vez completado, **haz commit** de los cambios en la rama `dev-py` (o `main`) y etiqueta la versión como `pygame-final` antes de la migración.

**Nota:** No te detengas en detalles menores; el objetivo es que el simulador en Python se vea bien y funcione a ~30-40 FPS para tener una referencia visual y de comportamiento para la migración.

---

## Parte 2: Migración a C++ — Objetivo y Alcance

La migración debe ser **exhaustiva y matemáticamente idéntica**. Todo el código Python que define la física, la atmósfera, el control, los vehículos, el renderizado (líneas y HUD) y la lógica de la aplicación debe ser traducido a C++17 con las siguientes librerías:

- **Raylib** (versión 5.0+): ventana, entrada, renderizado 3D/2D, audio.
- **GLM**: operaciones vectoriales/matriciales/cuaterniones.
- **Eigen**: resolución de sistemas lineales (para el tensor de inercia).

**No se aceptan simplificaciones ni cambios en la lógica.** El simulador en C++ debe comportarse exactamente igual que la versión Python en las siguientes pruebas:

- Vuelo recto y nivelado (nz ≈ 1.0, L ≈ W, T ≈ D).
- Viraje a 60° (nz ≈ 2.0, R ≈ v²/(g·tan(60°))).
- Pérdida en α > 28° (o con FBW desactivado).
- Conservación de energía con motor apagado (error < 0.5% en 30 s).
- Todas las teclas y modos de cámara deben funcionar igual.

### Estructura de carpetas final

```
.
├── pygame/                     # Código Python original (ya existe)
├── raylib/                      # Nuevo proyecto C++
│   ├── CMakeLists.txt
│   ├── src/
│   │   ├── main.cpp
│   │   ├── core/
│   │   │   ├── vecmath.hpp/cpp
│   │   │   ├── atmosphere.hpp/cpp
│   │   │   ├── dynamics.hpp/cpp
│   │   │   ├── environment.hpp/cpp
│   │   │   ├── world.hpp/cpp       # (el terreno procedural)
│   │   │   ├── constants.hpp
│   │   │   └── logging.hpp/cpp     # Logging binario
│   │   ├── vehicles/
│   │   │   ├── su57_config.hpp
│   │   │   ├── su57_aero.hpp/cpp
│   │   │   └── su57_mesh.hpp/cpp   # Geometría alámbrica (o modelo 3D)
│   │   ├── control/
│   │   │   └── fbw.hpp/cpp
│   │   ├── view/
│   │   │   ├── renderer.hpp/cpp    # Cámara, proyección, dibujo de líneas/terreno
│   │   │   ├── terrain_mesh.hpp/cpp # Malla suave (similar a Python)
│   │   │   ├── sky.hpp/cpp
│   │   │   ├── hud.hpp/cpp
│   │   │   ├── radar.hpp/cpp
│   │   │   ├── theme.hpp           # Colores y estilos
│   │   │   ├── units.hpp/cpp
│   │   │   └── weather_fx.hpp/cpp
│   │   ├── app/
│   │   │   ├── sim_loop.hpp/cpp
│   │   │   └── states.hpp/cpp       # Menú, carga, ajustes
│   │   └── combat/                  # (futuro)
│   └── assets/                     # Modelos, texturas, shaders (futuro)
├── docs/                           # Documentación (ya existe)
└── tests/                          # Tests de comparación (Python y C++)
```

**Todos los archivos Python de `pygame/src/` deben ser migrados** a su correspondiente archivo C++ en `raylib/src/`. La siguiente lista es exhaustiva:

- `pygame/src/core/vecmath.py` → `core/vecmath.hpp`
- `pygame/src/core/atmosphere.py` → `core/atmosphere.hpp/cpp`
- `pygame/src/core/dynamics.py` → `core/dynamics.hpp/cpp`
- `pygame/src/core/environment.py` → `core/environment.hpp/cpp`
- `pygame/src/core/world.py` → `core/world.hpp/cpp`
- `pygame/src/control/fbw.py` → `control/fbw.hpp/cpp`
- `pygame/src/vehicles/su57.py` → `vehicles/su57_config.hpp` y `vehicles/su57_aero.hpp/cpp`
- `pygame/src/vehicles/su57_mesh.py` → `vehicles/su57_mesh.hpp/cpp`
- `pygame/src/view/geometry.py` → `view/geometry.hpp` (contenedor de mallas)
- `pygame/src/view/render.py` → `view/renderer.hpp/cpp`
- `pygame/src/view/terrain_mesh.py` → `view/terrain_mesh.hpp/cpp`
- `pygame/src/view/sky.py` → `view/sky.hpp/cpp`
- `pygame/src/view/daynight.py` → `view/daynight.hpp/cpp`
- `pygame/src/view/weather_fx.py` → `view/weather_fx.hpp/cpp`
- `pygame/src/view/hud.py` → `view/hud.hpp/cpp`
- `pygame/src/view/radar.py` → `view/radar.hpp/cpp`
- `pygame/src/view/theme.py` → `view/theme.hpp`
- `pygame/src/view/units.py` → `view/units.hpp/cpp`
- `pygame/src/app/app.py` → `app/sim_loop.hpp/cpp` (y `states.hpp` para menú)
- `pygame/src/app/sim.py` → `app/sim_loop.hpp/cpp` (integración)
- `pygame/src/app/states.py` → `app/states.hpp/cpp`
- `pygame/src/combat/*.py` → `combat/` (migrar cuando esté listo)
- `pygame/src/sound/*.py` → `sound/` (migrar cuando esté listo)

**No omitas ningún archivo.** Si hay módulos que no están completos (combat, sound), migra la estructura y deja la implementación básica para futura expansión, pero la lógica principal (física, control, renderizado, HUD) debe estar completa.

---

## Parte 3: Restricciones técnicas y de diseño

- **Fidelidad matemática:** Usa las mismas fórmulas y constantes. No redondees ni simplifiques. Si en Python se usa `math.atan2`, en C++ usa `std::atan2`. Si se usa `np.linalg.solve`, usa `Eigen::LDLT`.
- **Estructura de datos:** La física debe mantener el mismo estado (pos, vel, quat, omega) y el mismo paso de integración RK4.
- **Logging:** Implementa el sistema de logging binario exactamente como se describió (estructura `FlightRecord` empaquetada, escritura en archivo cada N registros, lectura desde Python con `numpy.fromfile`).
- **Rendimiento:** Usa `-O3 -mcpu=apple-m1 -ffast-math` en CMake. No uses excepciones para flujo normal.
- **Código:** Comenta en inglés o español, pero siempre explica el *por qué* físico. Mantén los mismos nombres de variables que en Python para facilitar la comparación.
- **Pruebas:** Crea un pequeño programa de prueba que compare la salida de la física en C++ con la de Python (usando los logs) y verifique que la diferencia es < 0.1% para las variables principales.

---

## Parte 4: Plan de migración (fases)

1. **Infraestructura** (día 1): CMake, main.cpp con ventana vacía y bucle a 60 FPS.
2. **Matemáticas** (día 1-2): `vecmath.hpp` (GLM).
3. **Atmósfera** (día 2): `atmosphere.hpp/cpp`.
4. **Física** (día 3-4): `dynamics.hpp/cpp` (incluye logger).
5. **Entorno y terreno** (día 4): `environment.hpp/cpp`, `world.hpp/cpp`.
6. **Vehículo** (día 5): `su57_config.hpp`, `su57_aero.hpp/cpp`, `su57_mesh.hpp/cpp`.
7. **Control** (día 5): `fbw.hpp/cpp`.
8. **Renderizado básico** (día 6-7): `renderer.hpp/cpp` (cámara, líneas, mallas), `terrain_mesh.hpp/cpp`, `sky.hpp/cpp`.
9. **HUD y radar** (día 7-8): `hud.hpp/cpp`, `radar.hpp/cpp`, `theme.hpp`, `units.hpp/cpp`.
10. **Clima** (día 8): `weather_fx.hpp/cpp`, `daynight.hpp/cpp`.
11. **Integración** (día 9): `sim_loop.hpp/cpp`, conexión de teclas y modos.
12. **Validación** (día 10): Comparar con los logs de Python, ajustar discrepancias.
13. **Optimización** (día 11+): Añadir antialiasing, resoluciones múltiples, shaders básicos, y preparar para modelos 3D.

**Cada fase debe ser validada** con pruebas unitarias (en C++) o comparando con la salida de Python.

---

## Parte 5: Checklist final para la migración

- [ ] Todos los archivos Python listados están migrados a C++.
- [ ] La física es idéntica (pasan los tests de viraje, energía, pérdida).
- [ ] El logging binario produce archivos que se leen correctamente con el script Python.
- [ ] El HUD muestra los mismos datos que en Python (CAS, Mach, nz, etc.).
- [ ] La cámara tiene los mismos modos (cabina, persecución, órbita, flyby) y responde al zoom.
- [ ] El terreno se ve igual que en Python (malla suave con textura procedural).
- [ ] El cielo, estrellas, sol y luna se dibujan correctamente.
- [ ] El viento y la turbulencia afectan al avión como en Python.
- [ ] El fly-by-wire se activa/desactiva y los limitadores funcionan.
- [ ] El portaaviones y la pista son sólidos y el tren de aterrizaje contacta correctamente.
- [ ] El rendimiento es estable a 120+ FPS en M1 (con gráficos simples).
- [ ] El código está comentado y sigue la misma filosofía de diseño que el original.

---

## Parte 6: Prompt final para Claude Code

> **Claude,** tu tarea es doble:
>
> 1. **Termina las mejoras pendientes en el código Python** según lo descrito en la Parte 1, asegurándote de que el terreno se vea realista y que el rendimiento sea aceptable. Haz commit y etiqueta como `pygame-final`.
>
> 2. **Luego, migra todo el código Python a C++ con Raylib** siguiendo el plan de fases, las restricciones y el checklist. La migración debe ser **fiel y completa**; no omitas ningún archivo ni simplifiques la lógica. Usa GLM para matemáticas, Eigen para sistemas lineales y Raylib para gráficos. El proyecto debe compilar con Apple Clang en M1 con optimizaciones `-O3 -mcpu=apple-m1 -ffast-math`. Asegúrate de que el comportamiento sea idéntico al de la versión Python, y que el sistema de logging binario funcione.
>
> **Importante:** No puedes dar nada por supuesto; si un módulo Python tiene 500 líneas, el C++ debe tener la misma lógica, aunque puedas usar librerías para operaciones comunes. La validación con los tests de Python es obligatoria.
>
> **Entregables finales:** Código C++ compilable, `CMakeLists.txt` funcional, y un breve informe de validación (comparación de logs). La documentación (docs/) se copia a la raíz y se mantiene.

