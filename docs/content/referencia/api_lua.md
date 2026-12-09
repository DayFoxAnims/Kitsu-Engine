# Referencia Lua

## Namespaces

### `assets`

| Función | Implementación |
|---|---|
| `exists` | `l_assets_exists` |
| `read_text` | `l_assets_read_text` |
| `resolve` | `l_assets_resolve` |

### `component`

| Función | Implementación |
|---|---|
| `add` | `l_component_add` |
| `get` | `l_component_get` |
| `has` | `l_component_has` |
| `remove` | `l_component_remove` |
| `set` | `l_component_set` |

### `entity`

| Función | Implementación |
|---|---|
| `create` | `l_entity_create` |
| `destroy` | `l_entity_destroy` |
| `find` | `l_entity_find` |
| `find_all` | `l_entity_find_all` |
| `find_by_id` | `l_entity_find_by_id` |
| `get_name` | `l_entity_get_name` |
| `id` | `l_entity_id` |
| `name` | `l_entity_name` |
| `set_name` | `l_entity_set_name` |
| `valid` | `l_entity_valid` |

### `hierarchy`

| Función | Implementación |
|---|---|
| `get_children` | `l_hierarchy_get_children` |
| `get_parent` | `l_hierarchy_get_parent` |
| `is_ancestor` | `l_hierarchy_is_ancestor` |
| `set_parent` | `l_hierarchy_set_parent` |

### `input`

| Función | Implementación |
|---|---|
| `action_down` | `l_input_action_down` |
| `action_pressed` | `l_input_action_pressed` |
| `action_released` | `l_input_action_released` |
| `axis` | `l_input_axis` |

### `log`

| Función | Implementación |
|---|---|
| `error` | `l_log_error` |
| `info` | `l_log_info` |
| `warn` | `l_log_warn` |

### `scene`

| Función | Implementación |
|---|---|
| `current` | `l_scene_current` |
| `load` | `l_scene_load` |
| `reload` | `l_scene_reload` |

### `storage`

| Función | Implementación |
|---|---|
| `exists` | `l_storage_exists` |
| `read` | `l_storage_read` |
| `remove` | `l_storage_remove` |
| `write` | `l_storage_write` |

### `time`

| Función | Implementación |
|---|---|
| `dt` | `l_time_dt` |

### `transform`

| Función | Implementación |
|---|---|
| `get_position` | `l_transform_get_position` |
| `get_scale` | `l_transform_get_scale` |
| `set_position` | `l_transform_set_position` |
| `set_scale` | `l_transform_set_scale` |
| `translate` | `l_transform_translate` |

### `window`

| Función | Implementación |
|---|---|
| `get_fullscreen` | `l_window_get_fullscreen` |
| `get_size` | `l_window_get_size` |
| `get_vsync` | `l_window_get_vsync` |
| `quit` | `l_window_quit` |
| `set_fullscreen` | `l_window_set_fullscreen` |
| `set_size` | `l_window_set_size` |
| `set_vsync` | `l_window_set_vsync` |

