# Volumen 11 — Cómo se dibuja el mundo

> Todo lo que ves son segmentos de recta. No hay texturas, ni triángulos
> rellenos, ni iluminación. Este volumen explica cómo se pasa de un vector en
> el espacio a dos píxeles en la pantalla.

---

## 11.1 La cadena completa

```
Vértices del avión (ejes cuerpo)
        │  × Cᵀ  + posición
        ▼
Coordenadas del mundo (NED)
        │  − posición de cámara,  × M
        ▼
Coordenadas de cámara (x derecha, y arriba, z adelante)
        │  recorte contra el plano cercano
        ▼
Segmentos visibles
        │  división por z (proyección perspectiva)
        ▼
Píxeles
```

---

## 11.2 De cuerpo a mundo

Los vértices de la malla están en ejes cuerpo. Para ponerlos en el mundo:

$$\mathbf{p}_{mundo} = C^{T}\mathbf{p}_{cuerpo} + \mathbf{p}_{avión}$$

En numpy, para todos los vértices a la vez:

```python
Ct = quat_to_dcm(quat).T
world = self.mesh.vertices @ Ct.T + pos_ned
```

> **Por qué `vertices @ Ct.T` y no `Ct @ vertices`.** `vertices` es una matriz
> N×3 (una fila por vértice). Multiplicar por la derecha por $C^{TT} = C$
> aplica la rotación a cada fila. Es la forma vectorizada: **una sola llamada
> a BLAS para 339 vértices**, en vez de 339 productos matriz-vector en Python.

---

## 11.3 De mundo a cámara

La cámara tiene una posición y una orientación (`dcm`, con filas adelante,
derecha, abajo). El espacio de cámara usa el convenio gráfico habitual:

```
  x_cam  →  derecha de la pantalla
  y_cam  →  arriba de la pantalla
  z_cam  →  hacia dentro (profundidad)
```

Reordenando las filas de la dcm de la cámara:

```python
C = camera.dcm                      # filas: adelante, derecha, abajo
self.M = np.array([C[1], -C[2], C[0]])
#                 derecha  arriba  adelante
```

`-C[2]` porque la fila 2 apunta hacia **abajo** y en cámara la y va hacia
**arriba**.

```python
def to_camera(self, pts_ned):
    return (pts_ned - self.origin) @ self.M.T
```

---

## 11.4 Proyección perspectiva

La geometría es de triángulos semejantes. Un punto a distancia z de la cámara
y desplazamiento lateral x se proyecta a:

$$x_{pantalla} = c_x + f\frac{x}{z}, \qquad y_{pantalla} = c_y - f\frac{y}{z}$$

donde f es la **distancia focal en píxeles**:

$$f = \frac{W/2}{\tan(FOV/2)}$$

```python
self.focal = (self.vw * 0.5) / math.tan(camera.fov * 0.5)

def project(self, pcam):
    z = np.maximum(pcam[:, 2], 1e-4)
    sx = self.cx + self.focal * pcam[:, 0] / z
    sy = self.cy - self.focal * pcam[:, 1] / z
    return np.stack([sx, sy], axis=1)
```

El signo menos en `sy` es porque en pantalla la y crece **hacia abajo**.

**Todo el efecto de perspectiva —que las cosas lejanas parezcan pequeñas— es
esa división por z.** Nada más.

Con FOV = 65° y 1 244 px de ancho: f = 976 px. Un objeto de 20 m (el avión) a
54 m de distancia ocupa 20×976/54 = **361 px**.

---

## 11.5 Recorte: el paso que todo el mundo olvida

Este es el punto que separa un render que funciona de uno lleno de líneas
locas cruzando la pantalla.

**El problema:** si z < 0 (el punto está *detrás* de la cámara), la división
por z da un resultado con el signo invertido. El punto se proyecta al lado
opuesto de la pantalla. Una línea con un extremo delante y otro detrás se
dibuja atravesando toda la imagen.

**La solución:** recortar contra un plano cercano antes de proyectar.

```python
NEAR = 0.35   # metros

za, zb = a[:, 2], b[:, 2]
keep = (za > NEAR) | (zb > NEAR)      # descarta lo totalmente detrás
a, b, za, zb = a[keep], b[keep], za[keep], zb[keep]

# Interpola los extremos que quedan detrás
need_a = za <= NEAR
if need_a.any():
    t = (NEAR - za[need_a]) / (zb[need_a] - za[need_a])
    a[need_a] = a[need_a] + (b[need_a] - a[need_a]) * t[:, None]
```

El parámetro de interpolación t es donde el segmento corta el plano z = NEAR:

$$t = \frac{NEAR - z_a}{z_b - z_a}, \qquad \mathbf{p}_{corte} = \mathbf{a} + t(\mathbf{b}-\mathbf{a})$$

Todo con máscaras booleanas de numpy: se recortan miles de aristas sin un solo
bucle Python.

### Descarte por ventana

Después, se tiran las líneas que quedan completamente fuera:

```python
inside = ~(((pa[:,0] < r.left) & (pb[:,0] < r.left)) |
           ((pa[:,0] > r.right) & (pb[:,0] > r.right)) |
           ((pa[:,1] < r.top) & (pb[:,1] < r.top)) |
           ((pa[:,1] > r.bottom) & (pb[:,1] > r.bottom)))
```

Es un test conservador (no detecta diagonales que cruzan una esquina sin entrar)
pero es **muy barato** y elimina la mayoría. La regla de oro de la
optimización gráfica: descarta pronto, descarta barato.

---

## 11.6 La malla adaptativa del terreno

Dibujar el terreno con celdas de 100 m desde 10 km de altura sería una sopa de
píxeles y costaría carísimo. La malla adapta su tamaño:

```python
step = clamp(120.0 * (1.0 + altitude / 900.0), 120.0, 5000.0)
step = 2.0 ** round(math.log2(step / 120.0)) * 120.0   # potencias de 2
cn = round(center_n / step) * step                      # anclada a la rejilla
ce = round(center_e / step) * step
```

Dos decisiones importantes:

1. **Potencias de dos.** Si el espaciado cambiara continuamente, la malla
   parecería "respirar" al subir. Con saltos discretos, cambia de golpe y el
   ojo lo acepta como un cambio de nivel de detalle.

2. **Anclada a múltiplos del propio espaciado.** Si la malla se centrara
   exactamente bajo el avión, se desplazaría continuamente y parecería que el
   suelo "nada". Anclándola a la rejilla, el terreno se queda quieto y el
   avión se mueve sobre él, que es lo correcto.

Además hay caché: si la clave `(cn, ce, step)` no cambia, se reutiliza la malla
anterior sin recalcular nada.

### Atenuación por distancia

```python
zmid = (a[:,2] + b[:,2])[inside] * 0.5
f = np.clip(1.0 - zmid / fade, 0.10, 1.0)
col = (int(color[0]*f), int(color[1]*f), int(color[2]*f))
```

Las líneas lejanas se dibujan más oscuras. Es **la única señal de profundidad**
que tiene un render alámbrico sin caras ocultas, y es sorprendentemente eficaz:
sin ella, el terreno lejano y el cercano se confunden.

---

## 11.7 La escalera de cabeceo, sin trigonometría

La forma ingenua de dibujar una escalera de cabeceo es calcular su posición y
rotación en pantalla a partir de los ángulos de Euler. Es propenso a errores y
falla cerca de la vertical.

**La forma elegante:** construir la escalera en el mundo y dejar que la cámara
haga el trabajo.

Para cada barra de ángulo θ, se toman dos puntos a 12 km en la dirección
(rumbo actual ± semiancho, elevación θ):

```python
for dpsi in (-half, half):
    a = psi + dpsi
    d = np.array([math.cos(th)*math.cos(a),
                  math.cos(th)*math.sin(a),
                  -math.sin(th)])
    x, y, vis = r.world_to_screen(r.origin + d * 12000.0)
```

Al proyectarlos con la misma cámara que todo lo demás, **el alabeo y el cabeceo
salen solos**. No hay que rotar nada a mano, no hay casos especiales, y la
escalera queda exactamente donde la geometría dice que debe estar.

Es un principio general que conviene recordar: *cuando algo debe alinearse con
el mundo, constrúyelo en el mundo*.

---

## 11.8 Los tres símbolos del HUD

| Símbolo | Qué es | Cómo se calcula |
|---------|--------|-----------------|
| **Cruz blanca** | Hacia dónde **apunta** el morro | Proyectar el eje x del cuerpo a 9 km |
| **Círculo verde con alas** | Hacia dónde **se mueve** el avión | Proyectar el vector velocidad a 9 km |
| **Escalera** | Referencia de horizonte | Puntos a 12 km en cada elevación |

La **separación entre la cruz y el círculo** es directamente:

- **Vertical** → el ángulo de ataque α
- **Horizontal** → el derrape β **más la deriva por viento**

**Es α dibujado a escala en la pantalla.** No es una representación simbólica:
es geometría real. Si α = 5°, con f = 976 px la separación será
$976\tan(5°) = 85$ píxeles.

Este es probablemente el elemento más didáctico de todo el simulador: hace
visible el concepto que más cuesta entender.

---

## 11.9 La estética: terminal de fósforo

El estilo está centralizado en [`view/theme.hpp`](../raylib/src/view/theme.hpp) bajo cinco
reglas:

1. Negro absoluto de fondo. **La luz sólo la emiten los datos.**
2. Cuatro tintas: fósforo verde (nominal), ámbar (atención), cian (referencia
   y aire), rojo (peligro). Hueso para títulos.
3. Nada de esquinas redondeadas, degradados suaves ni transparencias
   decorativas. Rectángulos, reglas y bloques.
4. Todo en mayúsculas y sin acentos, como un teletipo.
5. Las barras no son continuas: son **segmentos discretos**, como un vúmetro
   de diodos. Un valor analógico leído por un instrumento digital viejo.

### Barras de segmentos

```python
def seg_bar(s, x, y, w, frac, color=PHOS, warn=1.01, segments=26, h=4):
    lit = int(round(clampf(frac, 0.0, 1.0) * segments))
    warn_seg = int(warn * segments)
    for i in range(segments):
        if i < lit:
            c = RED if i >= warn_seg else (AMBER if i >= warn_seg*0.8 else color)
        else:
            c = PHOS_LOW if i < warn_seg else RED_DIM
```

Los segmentos **apagados** también se dibujan (en verde muy oscuro), y los que
están más allá del límite se dibujan en rojo oscuro. Así la barra muestra a la
vez el valor **y** dónde está el límite, aunque estés lejos de él.

### Efectos de tubo

```python
self._scan = make_scanlines(vw, vh)    # líneas de barrido
self._vig = make_vignette(vw, vh)      # oscurecimiento de bordes
```

Ambas se **precalculan una sola vez** al cambiar el tamaño de la ventana, no
por fotograma. Son cientos de primitivas con canal alfa: dibujarlas 60 veces
por segundo costaría más que toda la escena 3D. Precalculadas, cada fotograma
son dos `blit` de superficie.

Se dibujan **antes** del HUD, para que la simbología quede nítida encima. Un
HUD borroso sería estilo mal aplicado.

---

## 11.10 La malla del Su-57

339 vértices, 419 aristas, en diez grupos con color propio.

| Grupo | Color | Aristas |
|-------|-------|---------|
| fuselage | gris acero | 200 |
| nozzle | rojo | 60 |
| canopy | cian claro | 42 |
| detail | gris oscuro | 36 |
| gear | hueso | 27 |
| wing | cian | 14 |
| lerx | cian oscuro | 14 |
| stab | violeta | 10 |
| vtail | ámbar | 8 |
| intake | verde oscuro | 8 |

El fuselaje se construye con 13 secciones transversales unidas
longitudinalmente. Cada sección es una **superelipse**:

```python
y = half_w * math.copysign(abs(c) ** 0.72, c)
z = (z_top if s > 0 else z_bot) * (abs(s) ** 0.85)
```

Con exponentes menores que 1, la sección se achata en los lados y marca las
aristas: exactamente la geometría facetada de un avión furtivo. Con exponente 1
sería una elipse suave y parecería un tubo.

### Calibración de la malla

Para depurar geometría, la única forma sensata es dibujarla en **vistas
ortogonales** (planta, perfil, frontal) sobre una rejilla métrica. En
perspectiva es imposible juzgar si una pieza está bien colocada.

Durante el desarrollo, esa vista reveló que las derivas verticales estaban
3 metros demasiado adelantadas: en perspectiva no se notaba, en perfil era
evidente al instante.

---

## 11.11 Rendimiento

Por fotograma, aproximadamente:

| Elemento | Aristas |
|----------|---------|
| Terreno (35×35) | ~2 450 |
| Avión + tren | 419 |
| Pista y estructuras | ~80 |
| Traza de trayectoria | hasta 700 |
| Vectores de fuerza | ~35 |
| HUD | ~150 |

Total: **~3 800 segmentos**. Las transformaciones y el recorte son numpy en
bloque (microsegundos). El trazado final es un bucle Python sobre
`pygame.draw.line`, que es la parte cara: ~3-5 ms.

A 60 fps hay 16,7 ms de presupuesto. Sobra margen.

**La lección de optimización:** todo lo que se pueda hacer en bloque con numpy
(transformar, recortar, descartar) se hace en bloque; sólo el trazado final,
que obliga a llamar a la API de dibujo una vez por línea, pasa por Python. Esa
separación es lo que hace viable un render alámbrico en Python puro.

---

**Anterior:** [Volumen 10 — Energía y maniobra](vol-10-energia-y-maniobra.md)
**Siguiente:** [Volumen 12 — Experimentos guiados](vol-12-experimentos.md)
