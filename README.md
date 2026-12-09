# KitsuEngine

Prototipo del viewport del editor: ventana SDL2 + OpenGL 3.3 Core con un grid
infinito renderizado por shader y navegación de cámara estilo Unity.

## Documentación

La documentación completa del motor está en [`docs/`](docs/README.md):

- Sitio web (HTML5 + CSS + Markdown) con contenido en `docs/content/`, visor en
  `docs/assets/js/` y estilos en `docs/assets/css/`.
- Generar el contenido embebido: `python3 docs/tools/build_docs.py`.
- Ver el sitio: abrir `docs/index.html` o servir con `python3 -m http.server`.

Cubre inicio, editor, escenas, componentes, render, UI, scripting, assets,
configuración, runtime, arquitectura, tutoriales y referencia.

## Build

```bash
cmake --preset linux-debug
cmake --build --preset linux-debug
./build/debug/kitsu
```

Dependencias del sistema (Debian/Ubuntu):

```bash
sudo apt install build-essential cmake ninja-build libsdl2-dev libglew-dev libglm-dev
```

Dear ImGui se clona vendorizado (rama docking, profundidad 1):

```bash
git clone --depth 1 --single-branch --branch docking \
  https://github.com/ocornut/imgui.git third_party/imgui
```

EnTT (header-only) se clona vendorizado, fijado a la versión 4.0.0:

```bash
git clone --depth 1 --single-branch --branch v4.0.0 \
  https://github.com/skypjack/entt.git third_party/entt
```

## Interfaz (docking)

El editor usa un dockspace con pestañas: `Viewport` al centro, `Jerarquía` a la
izquierda, `Propiedades` a la derecha y `Explorador` abajo (a todo el ancho,
aprox. un tercio de alto). Las pestañas se pueden arrastrar, agrupar, dividir y
redimensionar como en un editor estándar. La disposición se guarda en
`kitsu_layout.ini`.

## Explorador de archivos

Panel inferior preparado para mostrar assets y miniaturas.

- Modos de vista: **Cuadrícula** y **Lista**.
- Tamaño de iconos ajustable con el slider o con `Ctrl` + rueda del ratón
  mientras el cursor está sobre el panel.
- Por ahora está vacío; la estructura está preparada para poblarse con entradas
  y miniaturas/iconos del sistema (tema GTK).

## Menú

- `Archivo > Salir`
- `Editar`: copiar (`Ctrl+C`), cortar (`Ctrl+X`), pegar (`Ctrl+V`),
  duplicar (`Ctrl+D`), renombrar (`F2`) y eliminar (`Supr`).
- `Crear > Objeto 3D > Cubo` (crea una entidad con UUID, nombre, transform y
  `MeshRenderer` en la escena EnTT, y la selecciona)
- `Crear > Cámara` (crea una entidad con `CameraComponent` y gizmo visual en el
  viewport)
- `Ayuda > Acerca de KitsuEngine`

## Jerarquía

- Árbol de entidades con indentación por padre/hijo.
- Clic para seleccionar; `Ctrl` + clic para añadir/quitar de la selección;
  `Shift` + clic para seleccionar un rango. Clic en el espacio vacío del panel
  deselecciona todo.
- **Drag & drop**: arrastra una entidad sobre otra para emparentarla (si la
  arrastrada forma parte de la selección, se mueve toda la selección). Suelta
  en el espacio vacío para quitarle el padre. Se preserva el transform global y
  se rechazan ciclos.
- Doble clic o `F2` para renombrar en línea.
- Menú contextual: `Copiar`, `Cortar`, `Pegar`, `Duplicar`, `Renombrar`,
  `Eliminar`.

## Panel de propiedades

Siempre visible en la pestaña derecha. Sin selección muestra `Nada
seleccionado`. Con selección muestra un encabezado con el nombre del objeto, o
los nombres si hay dos, o `N objetos seleccionados` si hay más de dos.

- El nombre y el UUID se muestran solo con selección simple.
- Los componentes se muestran como secciones colapsables: `Transform`,
  `Mesh Renderer`, `Camera` (según los componentes presentes en la selección).
- Las secciones se pueden **reordenar con drag & drop** desde su cabecera. El
  orden es solo visual por ahora (preparado para serializarse más adelante).
- `Transform`: edición multi-selección por media/delta (posición, rotación Euler,
  escala).
- `Mesh Renderer`: color base.
- `Camera`: FOV, Near, Far y Primary.
- La escala no afecta a las cámaras: su matriz de mundo ignora la escala y el
  control de escala se deshabilita cuando la selección son solo cámaras.

## Selección en el viewport

- Clic sobre una entidad con malla o un gizmo de cámara la selecciona; `Shift` +
  clic añade o quita entidades de la selección.
- Clic en el vacío deselecciona todo (con `Shift` mantiene la selección).
- El picking usa un rayo contra el cubo transformado de cada entidad visible con
  `MeshRenderer`, y una caja de picking para entidades con `CameraComponent`.
- Los objetos seleccionados muestran un outline naranja en el viewport.
- Debajo de la barra de herramientas del viewport aparece `Previsualizar` cuando
  hay una cámara seleccionada. Si se activa, el viewport renderiza desde esa
  cámara; el checkbox permanece visible aunque deselecciones la cámara para poder
  desactivarlo.

## Herramientas y gizmos

La esquina superior izquierda del viewport tiene una barra flotante horizontal
con las herramientas (seleccionar, mover, rotar y escalar). También se cambian
con el teclado:

| Herramienta | Tecla |
|---|---|
| Seleccionar | `Q` |
| Mover | `W` |
| Rotar | `E` |
| Escalar | `R` |

- **Mover**: flechas en X/Y/Z; arrastra un eje para desplazar la selección.
- **Rotar**: tres anillos X/Y/Z; arrastra un anillo para rotar alrededor de ese
  eje.
- **Escalar**: ejes con cubos y un cubo central para escala uniforme.
- El gizmo se dibuja superpuesto con ImGui sobre la imagen del viewport, a
  tamaño constante en pantalla, y respeta la selección múltiple: el pivote es la
  media de las posiciones y las entidades hijas siguen a sus padres.
- `Alt` + LMB y `Ctrl` + LMB siguen orbitando aunque el cursor esté sobre un
  gizmo.

## Controles (estilo Unity)

| Acción | Control |
|---|---|
| Mirar alrededor | RMB (mantener) + mover ratón |
| Volar | RMB + `W` `A` `S` `D` |
| Subir / bajar | RMB + `E` / `Q` |
| Velocidad rápida / lenta | `Shift` / `Ctrl` mientras vuelas |
| Ajustar velocidad de vuelo | RMB + rueda |
| Orbitar alrededor del pivote | `Alt` + LMB |
| Orbitar (fallback sin Alt) | `Ctrl` + LMB |
| Pan | MMB |
| Zoom / dolly | Rueda |
| Enfocar el origen | `F` |
| Reset de cámara | `Home` |
| Recargar shaders | `F5` |
| Salir | `Esc` |

Nota: algunos gestores de ventanas de X11 capturan `Alt` + clic izquierdo. Si
no responde, usa `Ctrl` + LMB para orbitar.

## Enfoque

- El viewport se renderiza a un FBO con MSAA (color + depth) y se muestra como
  imagen dentro de la pestaña `Viewport` de ImGui.
- **Un solo draw call** para background + grid infinito dentro del viewport.
- El grid se calcula en el fragment shader por intersección rayo/plano `y = 0`,
  sin geometría, con antialiasing por derivadas y fade por distancia.
- La profundidad se escribe con `gl_FragDepth`, lista para mezclar geometría 3D.
- Cámara con pivote, orbit, pan y fly; amortiguación exponencial en el "focus".
- Escena ECS con EnTT, entidades con UUID estable y jerarquía padre/hijo.
- GLM proviene del sistema (`libglm-dev`), sin clonar dependencias.
- Picking por rayo y gizmos de mover/rotar/escalar dibujados con ImGui.
- Gizmo de cámara dibujado con líneas (debug renderer) para entidades con
  `CameraComponent`.
- C++20 con `-fno-exceptions -fno-rtti` para el código del motor.

## Estructura

```
src/core/      tipos, logging, math (GLM), UUID
src/platform/  ventana, input, contexto GL (SDL2), rutas de assets
src/gfx/       shaders, grid infinito, malla, FBO, render de escena
src/scene/     componentes y escena EnTT (selección, jerarquía)
src/editor/    cámara, picking, gizmos y paneles ImGui
assets/shaders grid.vert / grid.frag / cube.vert / cube.frag
```

## Siguiente hito

- Snap de transformaciones y orientación local/global del gizmo.
- Selección por rectángulo en el viewport.
- Primer mesh 3D con PBR y shadow map.
