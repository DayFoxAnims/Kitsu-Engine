# Render

## Pipeline de render

El motor renderiza con OpenGL 3.3 Core en un único pase fullscreen para el
viewport 2D y pases separados para escena y UI según el subsistema.

- Escena 3D: `MeshRenderer` + material + luces.
- Sprites 2D: `SpriteRenderer` con layers y sorting.
- UI: `Canvas` + `RectTransform` + widgets, con atlas de textura y SDF.

## Materiales

- Asset `.kmat` con `MaterialComponent` y slots.
- Compatibilidad con `baseColor` para el slot base.
- Opciones avanzadas: culling, blending, depth, render queue, opaco/cutout/transparente.

## Luces y sombras

- Luz direccional, puntual y de spot.
- Atenuación por rango y contribución de intensidad/color.
- Cono de spot con inner/outer cutoff.
- Sombras: depth maps por tipo, PCF, bias, normal bias, fuerza, suavidad,
  resolución, near/far.

## Sprites

- Tamaño, pivote, flip, filtro, wrap, layer y order.
- Sorting por capas.

## UI renderizada

- Atlas de fuentes y texturas.
- Draw batches jerárquico.
- 9-slice, tiled, filled.
- Scissor masks y alpha de canvas groups.

## Calidad

- MSAA, VSync, FPS limit, render scale, texture quality, anisotropic filtering.

## Véase también

- [Sistema UI](ui.md)
- [Qué es KitsuEngine](kitsu.md)
