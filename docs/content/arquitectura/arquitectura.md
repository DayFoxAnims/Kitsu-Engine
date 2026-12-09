# Arquitectura

## Módulos

- `core`: tipos, log, asset GUID/pack, project settings, input map, math, uuid, crypto, engine settings.
- `platform`: ventana y paths.
- `gfx`: GL, shaders, material, mesh, sprite, scene renderer, texture, UI font, UI renderer, grid, debug renderer, framebuffer.
- `scene`: ECS components, serializer, camera projection, UI input, layout, style, theme.
- `editor`: editor UI, camera, gizmo, view gizmo, picking, asset refs, icon cache, nanosvg, scene history, project manager.
- `scripting`: Lua bindings, script system, script types, build manager.
- `runtime`: runtime core, build settings, main loop, exporter, process.
- `main`: entrada del binario editor/runtime.

## Flujo de frame (runtime)

1. Pump de ventana e input.
2. Mapa de input.
3. Medición de delta time.
4. Pausas y acciones globales.
5. `scriptSystem.update`.
6. UI input update.
7. Render.

## Cómo añadir un componente

1. Declarar el struct en `src/scene/components.h`.
2. Serializar campos en `src/scene/scene_serializer.cpp`.
3. Registrar lectura/escritura en `src/scripting/script_system.cpp`.
4. Render y lógica en `src/gfx/` y `src/scene/`.

## Cómo añadir una binding Lua

1. Implementar función en `src/scripting/script_system.cpp`.
2. Registrar en el `lua_State` con `lua_setfield`.
3. Documentar en la documentación del scripting.

## Véase también

- [KitsuEngine](kitsu.md)
- [Render](render.md)
- [Scripting](scripting.md)
