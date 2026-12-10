# Física del vuelo — curso completo a partir del simulador

Este curso acompaña a un videojuego de simulación aérea con fines educativos.
Explica **todo** lo que hay dentro del simulador, desde cero, como material de
aula: los modelos son simplificados, con datos estimados y sin aplicación
fuera del juego. No supone conocimientos de aeronáutica. Sí supone que sabes qué es una derivada y
un vector; cuando haga falta algo más, se explica en el momento.

Los volúmenes están ordenados: cada uno usa lo del anterior. Se pueden leer de
corrido como un curso, o consultar sueltos.

## Cómo está organizado

| Vol | Título | Qué responde |
|-----|--------|--------------|
| [00](vol-00-matematicas.md) | **Las matemáticas que hacen falta** | Vectores, rotaciones, derivadas, cuaterniones, RK4. **Desde cero.** |
| [01](vol-01-fundamentos.md) | **Fundamentos y marcos de referencia** | ¿Respecto a qué se mide todo? ¿Qué es "arriba" en un avión invertido? |
| [02](vol-02-atmosfera.md) | **La atmósfera** | ¿Por qué un avión vuela distinto a 10 km que a nivel del mar? |
| [03](vol-03-aerodinamica.md) | **Sustentación y resistencia** | ¿Por qué vuela? ¿Qué le frena? ¿Qué es entrar en pérdida? |
| [04](vol-04-momentos-y-estabilidad.md) | **Momentos y estabilidad** | ¿Por qué el morro sube o baja solo? ¿Qué es un avión inestable? |
| [05](vol-05-cuerpo-rigido-6dof.md) | **Cuerpo rígido en 6 grados de libertad** | Las ecuaciones que realmente se integran. Cuaterniones y RK4. |
| [06](vol-06-fuerzas-ficticias.md) | **Centrípeta, centrífuga, Coriolis y G** | La parte que casi todo el mundo explica mal. |
| [07](vol-07-propulsion-y-termica.md) | **Propulsión y calentamiento** | ¿Por qué hay más empuje a Mach 1.8 que parado? ¿Por qué se calienta? |
| [08](vol-08-control-fly-by-wire.md) | **Fly-by-wire** | Cómo se pilota un avión que sin computadora no se puede pilotar. |
| [09](vol-09-entorno.md) | **Viento, turbulencia, suelo** | El aire nunca está quieto y el suelo empuja. |
| [10](vol-10-energia-y-maniobra.md) | **Energía y maniobra** | Por qué el combate aéreo es una guerra por la energía. |
| [11](vol-11-render-3d.md) | **Cómo se dibuja el mundo** | Proyección perspectiva, recorte y HUD, desde cero. |
| [12](vol-12-experimentos.md) | **Experimentos guiados** | 18 experimentos para *ver* cada volumen en el simulador. |
| [13](vol-13-arquitectura.md) | **Arquitectura del proyecto** | Cómo añadir aviones, IA, misiles o sonido sin romper nada. |
| [14](vol-14-tierra-luz-y-clima.md) | **Tierra, luz y clima** | Neumáticos, ciclo solar, suelo sólido, meteorología y la cobra. |
| [15](vol-15-terreno-gpu-y-muestreo.md) | **Terreno en GPU: muestreo y profundidad** | Nyquist, aliasing, z-buffer y perspectiva aérea. Siete bugs, dos ecuaciones. |
| [16](vol-16-balistica-y-guiado.md) | **Balística y guiado** | Por qué la bala cae y frena, y por qué un misil apunta a donde el blanco *estará*. |
| [17](vol-17-sonido.md) | **Sonido: voz, motor y DSP** | Cuatro capas de motor sintetizadas y una cola de voz con prioridades tipo RI-65. |

## Tres rutas de lectura

**Si vienes sin base matemática:** 00 → 01 → 02 → 03 → 06 → 12. El volumen 00
introduce cada herramienta con la pregunta física que la hizo necesaria.

**Si ya sabes matemáticas y quieres la física:** 01 → 03 → 04 → 05 → 06 → 10.

**Si tienes prisa:**
1. Volumen 01 (§ marcos de referencia) — sin esto nada tiene sentido.
2. Volumen 03 (§ sustentación) — el corazón de todo.
3. Volumen 06 (§ centrípeta) — la parte que casi todo el mundo explica mal.
4. Volumen 12 — y a volar con una pregunta concreta en la cabeza.

## Convenios usados en todos los volúmenes

- **Negrita** para vectores: **v**, **F**, **ω**.
- Sistema internacional siempre en la física (metros, kilos, segundos,
  newtons, radianes). La pantalla convierte a nudos y pies porque es lo que
  usa la aviación real, pero por dentro **nunca** hay unidades mixtas.
- Los ejemplos numéricos usan el Su-57 del simulador: masa 28 000 kg,
  superficie alar 78,8 m², envergadura 14,1 m.
- Cada fórmula importante lleva al lado el archivo y la función donde está
  implementada, así:  → [`vehicles/su57_aero.cpp`](../raylib/src/vehicles/su57_aero.cpp) `Aerodynamics::lift_coefficient()`

## Mapa del código

```
raylib/src/
  core/                          FÍSICA GENÉRICA (no conoce ningún aparato)
    vecmath.hpp        Cuaterniones y matrices de rotación         → Vol 00, 01, 05
    constants.hpp      Constantes físicas                          → Vol 01
    atmosphere.cpp     Atmósfera estándar, velocidades, q dinámica → Vol 02
    dynamics.cpp       Newton-Euler 6DOF, RK4, contacto con suelo  → Vol 05, 06, 09
    environment.cpp    Viento, turbulencia, térmicas               → Vol 09
    world.cpp          Terreno procedural, mar, portaaviones       → Vol 09, 14
    logging.cpp        Registro binario de vuelo                   → Vol 13
  vehicles/                      EL SU-57
    su57_config.hpp    Masas, inercias, motor, tren                → Vol 03, 07, 09
    su57_aero.cpp      Aerodinámica, motor y térmica               → Vol 03, 04, 07
    su57_mesh.cpp      Malla alámbrica                             → Vol 11
  control/
    fbw.cpp            Fly-by-wire por inversión dinámica, toberas → Vol 08
  combat/
    weapons.cpp        Cañón, misil R-77, explosiones              → Vol 16
    ai.cpp             IA de combate (esqueleto, desconectada)     → Vol 13
  sound/
    sound.cpp          Mezclador, stream, voz y eventos                 → Vol 17
    engine.cpp         Sintesis de las diez capas                      → Vol 17
    rita.cpp           Cola de voz con prioridades                     → Vol 17
    dsp.hpp            Filtros, ruido y saturacion                     → Vol 17
  view/                          PRESENTACIÓN (no modifica la física)
    ui.cpp             Tipografía condensada y paneles de cristal  → Vol 11
    theme.hpp          Paleta y primitivas de estilo               → Vol 11
    geometry.hpp       Contenedor genérico de mallas               → Vol 11
    renderer.cpp       Cámara, proyección, planos de recorte       → Vol 11, 15
    terrain_mesh.cpp   Terreno en anillos de detalle, en GPU       → Vol 15
    scenery.cpp        Bosque de pinos                             → Vol 15
    airfields.cpp      Pistas, luces de pista, torres              → Vol 14
    sky.cpp            Sol, luna, estrellas                        → Vol 14
    daynight.cpp       Ciclo solar e iluminación procedural        → Vol 14
    weather_fx.cpp     Nubes, lluvia, relámpagos                   → Vol 14
    units.hpp          Sistemas de unidades para la pantalla       → Vol 14
    radar.cpp          Minimapa holográfico                        → Vol 11, 13
    worldmap.cpp       Mapa desplegable                            → Vol 13
    hud.cpp            HUD, panel lateral traslúcido y ayuda       → Vol 11
  app/
    sim_loop.cpp       Simulador de vuelo, paso fijo               → Vol 05
    states.cpp         Carga, menú, ajustes                        → Vol 13
    config.cpp         Ajustes persistentes (JSON)                 → Vol 13
  main.cpp             Ventana, bucle, modo por lotes              → Vol 13
raylib/tests/
  physics_tests.cpp    Pruebas de física                           → todos
  sound_tests.cpp      Pruebas de la síntesis (sin tarjeta)        → Vol 17
raylib/tools/
  render_sounds.cpp    Banco de escucha: WAVs sin abrir el juego   → Vol 17
tools/
  gen_rita.py          Genera el catálogo de voz de Rita           → Vol 17
```

Los volúmenes 11 y 13 están pendientes de reescribir: describen un render por
software y una estructura de módulos que ya no existen. El código actual dibuja
con la GPU y se organiza como arriba.

Ver [Volumen 13](vol-13-arquitectura.md) para las reglas de dependencia y cómo
añadir un aparato nuevo.

## Una advertencia honesta

Este simulador es **físicamente correcto en su estructura** pero
**aproximado en sus datos**. Las ecuaciones de Newton-Euler, la atmósfera
estándar, la cinemática del viraje y la conservación de energía son exactas.
Los coeficientes aerodinámicos del Su-57 son *estimaciones razonadas* a partir
de la geometría pública y de aviones parecidos: los datos reales no son
públicos. Un cambio de un 20 % en `cd0_clean` cambiaría la velocidad máxima
notablemente.

Dicho de otro modo: **los mecanismos son reales, los números son plausibles.**
Sirve para entender la física, no para certificar un avión.
