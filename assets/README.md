# assets

Material auxiliar del proyecto. No es el recurso que carga el simulador en
tiempo de ejecucion (eso vive en `raylib/resources/`); aqui van referencias de
diseno y paquetes de terceros que se usan para construir la interfaz.

## Estructura

```
assets/
├── reference/ui/            Referencias visuales para menus y HUD
└── thirdparty/kenney/       Paquetes de arte de Kenney (CC0)
```

### reference/ui

Capturas y conceptos que sirven de guia de estilo. El sufijo `-hud` marca la
version con la capa de interfaz simulada; la version sin sufijo es solo la
imagen base.

| Archivo | Contenido |
|---------|-----------|
| `loading-screen-01-runway-dusk.jpg` | Su-57 en pista al anochecer |
| `loading-screen-01-runway-dusk-hud.jpg` | La misma imagen con briefing y barra de carga |
| `loading-screen-02-wireframe.jpg` | Silueta alambre sobre fondo negro |
| `loading-screen-02-wireframe-hud.jpg` | La misma silueta con telemetria de operacion |
| `loading-screen-03-hangar-loadout.jpg` | Hangar con diagrama de armamento |
| `main-menu-01-hangar.jpg` | Vista frontal del avion en hangar para el menu |
| `settings-01-graphics.jpg` | Menu de ajustes graficos sobre cabina |

### thirdparty/kenney

Paquetes originales sin modificar. Conservan su `License.txt`, sus previews y
su estructura interna; solo se renombro la carpeta raiz a kebab-case.

| Carpeta | Paquete |
|---------|---------|
| `crosshair-pack/` | Kenney Crosshair Pack, miras para el HUD |
| `input-prompts-1.5/` | Kenney Input Prompts 1.5, iconos de teclas y mandos |

Ambos son CC0. La atribucion no es obligatoria pero se mantiene el aviso
original en cada `License.txt`.
