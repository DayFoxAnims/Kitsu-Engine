# Interfaz del editor

## Pantalla principal

El editor usa un dockspace con pestañas: *Viewport* (centro), *Jerarquía*
(izquierda), *Propiedades* (derecha) y *Explorador* (abajo). La disposición se
guarda en `kitsu_layout.ini`.

## Viewport

- Vista 3D con grid infinito y navegación tipo Unity.
- Modo 2D: vista frontal XY, grid XY, herramientas restringidas.
- Brújula de vistas con Numpad 1/3/7, Vista > Brújula y modo 2D.
- Barra de herramientas flotante: seleccionar, mover, rotar, escalar.
- Snapping a grid/píxel y modo de celda.

| Herramienta | Tecla |
|---|---|
| Seleccionar | `Q` |
| Mover | `W` |
| Rotar | `E` |
| Escalar | `R` |

## Jerarquía

Árbol de entidades con indentación por padre/hijo, selección múltiple con
`Ctrl`/`Shift`, drag & drop para emparentar, doble clic/F2 para renombrar,
menú contextual: copiar, cortar, pegar, duplicar, renombrar, eliminar.

## Inspector

Panel derecho con secciones de componentes. Reordenables con drag & drop.

## Herramientas de edición

- Copy/cut/paste/duplicate/rename/delete (`Ctrl+C/X/V/D`, `F2`, Supr).
- Crear objetos 3D y 2D desde menú.
- Cambiar tipos de componentes desde el inspector.

## Véase también

- [Qué es KitsuEngine](kitsu.md)
- [Render](render.md)
- [Sistema UI](ui.md)
