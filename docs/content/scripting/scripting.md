# Scripting Lua

## Ciclo de vida

Por script component: `on_create`, `on_update`, `on_destroy`; con estados
enabled/desabled que disparan los hooks correspondientes.

## API globales

- `entity`: `find`, `find_all`, `find_by_id`, `valid`, `create`, `destroy`,
  `set_name`.
- `transform`: posición, escala, rotación y `translate`.
- `hierarchy`: `get_parent`, `set_parent`, `get_children`, `is_ancestor`.
- `component`: `has`, `get`, `set`, `add`, `remove`.
- `scene`: `load`, `reload`, `current`.
- `assets`: `exists`, `read_text`, `resolve`.
- `storage`: `read`, `write`, `exists`, `remove`.
- `window`: `set_fullscreen`, `get_fullscreen`, `set_vsync`, `get_vsync`,
  `set_size`, `get_size`, `quit`.
- `log`: `info`, `warn`, `error`.
- `input`: acciones, ejes, gamepad.
- `time`: tiempo y delta.

## Bindings por componente

Cada componente tiene campos accesibles: `Transform`,
`MeshRenderer`, `SpriteRenderer`, `Camera`, `Light`, `Canvas`, `RectTransform`,
widgets UI, `Visibility`, etc.

## Sandbox

- Se retiran `os`, `io`, `package`, `dofile`, `loadfile`, `require`, `debug`.
- Permite Lua embebido con bindings C++.

## Depuración

- Logs de script y salida del runtime.
- Errores en hooks se propagan al log del engine.

## Véase también

- [Sistema UI](ui.md)
- [Interfaz del editor](editor/editor.md)
- [KitsuEngine](kitsu.md)
