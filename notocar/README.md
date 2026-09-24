# No tocar

Aquí está la **primera versión del simulador, en Python y pygame**, congelada.
No se mantiene ni se corrige. El simulador es el de C++, en `raylib/`.

Se conserva como referencia histórica: fue el modelo contra el que se validó la
migración (las dos implementaciones coincidían en 1,7e-13 % sobre 20 s de vuelo)
y el código fuente citado en los comentarios `Traduccion de notocar/pygame/...`
del C++.

El contenido es exactamente el de su último estado propio, el commit
`5c944fd` (la etiqueta `pygame-final` más el arreglo de la malla suave que se
hizo inmediatamente después).

## Diferencias conocidas con el C++

Después de congelarlo se encontraron en el C++ errores que venían de aquí y que
aquí **siguen presentes**:

- Consumo de combustible 9,8 veces excesivo: el consumo específico se
  convierte de kg/(kgf·h) sin dividir por g.
- El mar no es sólido: la superficie sobre el agua es el fondo, y el avión
  puede hundirse hasta tocarlo.
- Un impacto contra el terreno no se detecta si algún punto de contacto ya
  penetra el suelo.
- La velocidad de giro diverge al encabritar (divide por la velocidad
  horizontal).
- Algunos textos del panel explican mal la física (calentamiento del morro
  "por fricción", la deriva de Coriolis, "L>W sube").

La carpeta `pygame/raylib/` es un esqueleto vacío del arranque de la migración
que quedó dentro de la instantánea; no es el C++ actual.
