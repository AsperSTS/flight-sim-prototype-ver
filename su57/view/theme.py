"""
Tema visual: terminal de fosforo, brutalismo sovietico.

Reglas del estilo, para que todo el programa las respete:
  1. Negro absoluto de fondo. La luz solo la emiten los datos.
  2. Cuatro tintas y ninguna mas: fosforo verde (nominal), ambar (atencion),
     cian (referencia y aire), rojo (peligro). Hueso para titulos.
  3. Nada de esquinas redondeadas, nada de degradados suaves, nada de
     transparencias decorativas. Rectangulos, reglas y bloques.
  4. Todo en mayusculas y sin acentos, como un teletipo de 1980.
  5. Las barras no son continuas: son segmentos discretos, como un vumetro
     de diodos. Un valor analogico leido por un instrumento digital viejo.
"""

import pygame

# --- Tintas ---------------------------------------------------------------
VOID      = (3, 5, 4)          # fondo absoluto
INK       = (8, 11, 9)         # fondo de panel
INK_HI    = (14, 20, 16)       # fondo de fila resaltada
GRID      = (18, 26, 21)       # lineas de rejilla muy tenues

PHOS      = (0, 255, 102)      # fosforo verde: valor nominal
PHOS_MID  = (0, 176, 74)
PHOS_DIM  = (0, 104, 46)
PHOS_LOW  = (0, 58, 28)

AMBER     = (255, 178, 0)      # atencion
AMBER_DIM = (150, 104, 0)

CYAN      = (0, 212, 255)      # referencia, aire, cinematica
CYAN_DIM  = (0, 112, 136)

RED       = (255, 48, 32)      # peligro
RED_DIM   = (140, 26, 18)

BONE      = (226, 230, 214)    # titulos y texto de maxima jerarquia
STEEL     = (92, 106, 98)      # texto secundario
STEEL_DIM = (52, 62, 57)       # texto terciario / unidades

# --- Tintas de los vectores de fuerza (deben distinguirse sobre negro) ----
C_LIFT    = (0, 255, 102)      # sustentacion: fosforo
C_DRAG    = (255, 48, 32)      # resistencia: rojo
C_THRUST  = (255, 178, 0)      # empuje: ambar
C_WEIGHT  = (0, 212, 255)      # peso: cian
C_NET     = (226, 230, 214)    # resultante: hueso
C_CENTRI  = (208, 96, 255)     # centripeta: violeta (unica excepcion)
C_VEL     = (0, 255, 210)      # vector velocidad
C_WIND    = (0, 112, 136)      # viento

# --- Malla del avion ------------------------------------------------------
PART_COLORS = {
    'fuselage': (150, 166, 156),
    'wing':     (0, 212, 255),
    'lerx':     (0, 132, 168),
    'vtail':    (255, 178, 0),
    'stab':     (208, 96, 255),
    'canopy':   (0, 255, 210),
    'nozzle':   (255, 48, 32),
    'gear':     (226, 230, 214),
    'intake':   (0, 104, 46),
    'detail':   (60, 72, 66),
}

TERRAIN     = (0, 92, 44)      # rejilla del suelo
TERRAIN_FAR = (0, 40, 22)
RUNWAY      = (226, 230, 214)
STRUCTURE   = (0, 112, 136)


# ==========================================================================
def font(size, bold=False):
    """Monoespaciada obligatoria: las columnas de digitos deben cuadrar."""
    for name in ("Menlo", "DejaVu Sans Mono", "Andale Mono", "Consolas",
                 "Courier New", "monospace"):
        try:
            f = pygame.font.SysFont(name, size, bold=bold)
            if f:
                return f
        except Exception:
            continue
    return pygame.font.Font(None, size)


class Fonts:
    def __init__(self):
        self.micro = font(9)
        self.tiny = font(10)
        self.small = font(11)
        self.norm = font(12)
        self.bold = font(12, True)
        self.head = font(12, True)
        self.title = font(17, True)
        self.big = font(21, True)
        self.huge = font(34, True)


# ==========================================================================
#  PRIMITIVAS DE DIBUJO DEL ESTILO
# ==========================================================================
def rule(s, x0, x1, y, color=PHOS_LOW, weight=1):
    """Regla horizontal. El separador basico del panel."""
    pygame.draw.rect(s, color, (x0, y, x1 - x0, weight))


def frame(s, rect, color=PHOS_DIM, weight=1):
    pygame.draw.rect(s, color, rect, weight)


def corners(s, rect, color=PHOS, size=7, weight=2):
    """Corchetes en las cuatro esquinas: marca de encuadre militar."""
    x, y, w, h = rect
    for (cx, cy, dx, dy) in ((x, y, 1, 1), (x + w, y, -1, 1),
                             (x, y + h, 1, -1), (x + w, y + h, -1, -1)):
        pygame.draw.rect(s, color, (min(cx, cx + dx * size), cy - (weight if dy < 0 else 0),
                                    size, weight))
        pygame.draw.rect(s, color, (cx - (weight if dx < 0 else 0),
                                    min(cy, cy + dy * size), weight, size))


def block_label(s, f, x, y, num, text, color=PHOS, width=None):
    """Encabezado de seccion: numero en bloque invertido + titulo + regla.

        [02] FUERZAS ────────────────────────────

    El bloque invertido es la marca visual mas fuerte del panel; por eso
    solo la llevan los encabezados de seccion y nada mas.
    """
    tag = f.render(f" {num} ", True, VOID)
    pygame.draw.rect(s, color, (x, y, tag.get_width(), tag.get_height()))
    s.blit(tag, (x, y))
    tx = x + tag.get_width() + 6
    lbl = f.render(text.upper(), True, color)
    s.blit(lbl, (tx, y))
    if width:
        ly = y + tag.get_height() // 2
        rule(s, tx + lbl.get_width() + 6, x + width, ly, PHOS_LOW)
    return y + tag.get_height() + 5


def seg_bar(s, x, y, w, frac, color=PHOS, warn=1.01, segments=26, h=4):
    """Barra de segmentos discretos, tipo vumetro de diodos.

    Se lee de un golpe y no finge una precision que el dato no tiene.
    """
    gap = 1
    sw = max(1.0, (w - gap * (segments - 1)) / segments)
    lit = int(round(clampf(frac, 0.0, 1.0) * segments))
    warn_seg = int(warn * segments)
    for i in range(segments):
        px = x + i * (sw + gap)
        if i < lit:
            c = RED if i >= warn_seg else (AMBER if i >= warn_seg * 0.8 else color)
        else:
            c = PHOS_LOW if i < warn_seg else RED_DIM
        pygame.draw.rect(s, c, (px, y, sw, h))


def center_bar(s, x, y, w, frac, color=CYAN, h=4):
    """Barra bipolar con cero en el centro: para posicion de superficies."""
    mid = x + w // 2
    pygame.draw.rect(s, PHOS_LOW, (x, y, w, h))
    pygame.draw.rect(s, STEEL, (mid, y - 2, 1, h + 4))
    f = clampf(frac, -1.0, 1.0)
    px = int(f * (w // 2))
    if px >= 0:
        pygame.draw.rect(s, color, (mid, y, max(1, px), h))
    else:
        pygame.draw.rect(s, color, (mid + px, y, max(1, -px), h))


def clampf(v, lo, hi):
    return lo if v < lo else (hi if v > hi else v)


# ==========================================================================
def make_scanlines(w, h, spacing=3, alpha=26):
    """Rejilla de lineas de barrido, precalculada una vez.

    Es una textura de una sola pasada: dibujarla linea a linea cada cuadro
    costaria mas que toda la escena 3D.
    """
    surf = pygame.Surface((w, h), pygame.SRCALPHA)
    for y in range(0, h, spacing):
        pygame.draw.line(surf, (0, 0, 0, alpha), (0, y), (w, y))
    return surf


def make_vignette(w, h, strength=120, depth=0.30):
    """Oscurecimiento de bordes: curvatura del tubo de rayos catodicos.

    Se construye como anillos concentricos huecos dibujados de fuera hacia
    dentro. Con rectangulos rellenos cada uno taparia al anterior y el
    degradado no aparaceria.
    """
    surf = pygame.Surface((w, h), pygame.SRCALPHA)
    band = max(1, int(min(w, h) * depth / 30))
    for i in range(30):
        inset = i * band
        if inset * 2 >= min(w, h):
            break
        a = int(strength * ((1.0 - i / 30.0) ** 2.2))
        if a <= 0:
            continue
        pygame.draw.rect(surf, (0, 0, 0, a),
                         (inset, inset, w - 2 * inset, h - 2 * inset), band)
    return surf
