# Assets

## Concepto

El motor usa un sistema de assets con GUIDs y caché de resolución de rutas.

## Tipos de asset

- Escenas: `.kscene`.
- Materiales: `.kmat`.
- Temas: `.ktheme`.
- Texturas, modelos, scripts, prefabs, etc.

## Flujo

1. Carga de asset por path o GUID.
2. Resolución de rutas y fallback.
3. Cache de assets en memoria.

## Export y paquetes

- Modo de datos embebidos u externalizados.
- Paquete `.kpack`.
- Cifrado opcional.

## Véase también

- [Referencia rápida](api.md)
- [KitsuEngine](kitsu.md)
