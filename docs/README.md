# Física del vuelo — curso completo a partir del simulador

Esta carpeta explica **todo** lo que hay dentro del simulador, desde cero. No
supone conocimientos de aeronáutica. Sí supone que sabes qué es una derivada y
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
  implementada, así:  → [`vehicles/su57.py`](../su57/vehicles/su57.py) `lift_coefficient()`

## Mapa del código

```
su57/
  core/                     FÍSICA GENÉRICA (no conoce ningún aparato)
    vecmath.py       Cuaterniones y matrices de rotación         → Vol 00, 01, 05
    atmosphere.py    Atmósfera estándar, velocidades, q dinámica → Vol 02
    dynamics.py      Newton-Euler 6DOF, RK4, contacto con suelo  → Vol 05, 06, 09
    environment.py   Viento, turbulencia, térmicas, terreno      → Vol 09
  vehicles/                 LOS APARATOS (uno por módulo)
    __init__.py      Registro y VehicleProfile                   → Vol 13
    su57.py          Aerodinámica, motor y térmica del Su-57     → Vol 03, 04, 07
    su57_mesh.py     Malla alámbrica                             → Vol 11
  control/
    fbw.py           Fly-by-wire por inversión dinámica          → Vol 08
  view/                     PRESENTACIÓN (no modifica la física)
    theme.py         Paleta y primitivas de estilo               → Vol 11
    geometry.py      Contenedor genérico de mallas               → Vol 11
    render.py        Cámara, proyección, recorte                 → Vol 11
    sky.py           Cielo, estrellas, color del terreno         → Vol 11, 14
    daynight.py      Ciclo solar e iluminacion procedural         → Vol 14
    weather_fx.py    Nubes, lluvia, rayos, viento visible         → Vol 14
    units.py         Sistemas de unidades para la pantalla        → Vol 14
    radar.py         Minimapa circular                           → Vol 11, 13
    hud.py           HUD y leyenda lateral                       → Vol 11
  app/
    app.py           Ventana, máquina de estados, bucle          → Vol 13
    states.py        Carga, menú, ajustes                        → Vol 13
    sim.py           Simulador de vuelo                          → Vol 05 (§ paso fijo)
```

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
