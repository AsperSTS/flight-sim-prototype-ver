# Su-57 · Simulador de dinámica de vuelo

Videojuego educativo para **entender la física del vuelo jugando**. Todo son modelos simplificados y de ficción.

## Qué incluye

- Física 6 grados de libertad a 240 Hz (Runge-Kutta 4).
- Las seis fuerzas dibujadas como flechas 3D y ángulo de ataque a escala.
- Velo por G en primera persona y modo multijugador.
- Pruebas que verifican viraje y conservación de energía contra soluciones analíticas.
- Curso de 17 volúmenes en [`docs/`](docs/README.md).

## Cómo jugarlo

Requiere `cmake`, `glm` y `eigen`:

```bash
brew install cmake glm eigen
./compilar.sh volar
```

En Windows usa PowerShell con Visual Studio 2022 (Build Tools) y CMake. raylib ya viene incluido.

## Assets

Modelos hechos en Blender, videos generados con Omni 1.2 y audio con modelos abiertos de voz. Los sprites de [Kenney](https://kenney.nl) son CC0.

## Licencia

[MIT](LICENSE).
