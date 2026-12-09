window.KITSU_DOCS = {
  "arquitectura/arquitectura": {
    "title": "Arquitectura",
    "section": "arquitectura",
    "order": 0,
    "markdown": "# Arquitectura\n\n## Módulos\n\n- `core`: tipos, log, asset GUID/pack, project settings, input map, math, uuid, crypto, engine settings.\n- `platform`: ventana y paths.\n- `gfx`: GL, shaders, material, mesh, sprite, scene renderer, texture, UI font, UI renderer, grid, debug renderer, framebuffer.\n- `scene`: ECS components, serializer, camera projection, UI input, layout, style, theme.\n- `editor`: editor UI, camera, gizmo, view gizmo, picking, asset refs, icon cache, nanosvg, scene history, project manager.\n- `scripting`: Lua bindings, script system, script types, build manager.\n- `runtime`: runtime core, build settings, main loop, exporter, process.\n- `main`: entrada del binario editor/runtime.\n\n## Flujo de frame (runtime)\n\n1. Pump de ventana e input.\n2. Mapa de input.\n3. Medición de delta time.\n4. Pausas y acciones globales.\n5. `scriptSystem.update`.\n6. UI input update.\n7. Render.\n\n## Cómo añadir un componente\n\n1. Declarar el struct en `src/scene/components.h`.\n2. Serializar campos en `src/scene/scene_serializer.cpp`.\n3. Registrar lectura/escritura en `src/scripting/script_system.cpp`.\n4. Render y lógica en `src/gfx/` y `src/scene/`.\n\n## Cómo añadir una binding Lua\n\n1. Implementar función en `src/scripting/script_system.cpp`.\n2. Registrar en el `lua_State` con `lua_setfield`.\n3. Documentar en la documentación del scripting.\n\n## Véase también\n\n- [KitsuEngine](kitsu.md)\n- [Render](render.md)\n- [Scripting](scripting.md)\n"
  },
  "assets/assets": {
    "title": "Assets",
    "section": "assets",
    "order": 0,
    "markdown": "# Assets\n\n## Concepto\n\nEl motor usa un sistema de assets con GUIDs y caché de resolución de rutas.\n\n## Tipos de asset\n\n- Escenas: `.kscene`.\n- Materiales: `.kmat`.\n- Temas: `.ktheme`.\n- Texturas, modelos, scripts, prefabs, etc.\n\n## Flujo\n\n1. Carga de asset por path o GUID.\n2. Resolución de rutas y fallback.\n3. Cache de assets en memoria.\n\n## Export y paquetes\n\n- Modo de datos embebidos u externalizados.\n- Paquete `.kpack`.\n- Cifrado opcional.\n\n## Véase también\n\n- [Referencia rápida](api.md)\n- [KitsuEngine](kitsu.md)\n"
  },
  "configuracion/configuracion": {
    "title": "Configuración",
    "section": "configuracion",
    "order": 0,
    "markdown": "# Configuración\n\n## Project settings\n\n- General: versión, escena inicial, escena fallback, safe mode.\n- Window: modo, resolución, resizable, maximizado, cursor, captura.\n- Quality: preset, VSync, FPS limit, MSAA, render scale, sombras, texture quality.\n- Rendering: FOV fallback, near/far, aspect, HDR, post-processing.\n- Audio: master/music/SFX/UI volumes, mute in background.\n- Input: sensibilidad, invert Y, deadzone, teclado/mouse/gamepad.\n- Physics: fixed timestep, gravity, max delta, solver.\n- Runtime: pause on focus loss, allow pause, FPS overlay, single instance.\n- Debug: log level, log file, verbose console, stats.\n- Assets: export data mode, encrypt pack.\n\n## Editor\n\n- `kitsu_layout.ini`: disposición de dockspace.\n\n## Véase también\n\n- [Referencia rápida](api.md)\n- [KitsuEngine](kitsu.md)\n"
  },
  "editor/editor": {
    "title": "Interfaz del editor",
    "section": "editor",
    "order": 0,
    "markdown": "# Interfaz del editor\n\n## Pantalla principal\n\nEl editor usa un dockspace con pestañas: *Viewport* (centro), *Jerarquía*\n(izquierda), *Propiedades* (derecha) y *Explorador* (abajo). La disposición se\nguarda en `kitsu_layout.ini`.\n\n## Viewport\n\n- Vista 3D con grid infinito y navegación tipo Unity.\n- Modo 2D: vista frontal XY, grid XY, herramientas restringidas.\n- Brújula de vistas con Numpad 1/3/7, Vista > Brújula y modo 2D.\n- Barra de herramientas flotante: seleccionar, mover, rotar, escalar.\n- Snapping a grid/píxel y modo de celda.\n\n| Herramienta | Tecla |\n|---|---|\n| Seleccionar | `Q` |\n| Mover | `W` |\n| Rotar | `E` |\n| Escalar | `R` |\n\n## Jerarquía\n\nÁrbol de entidades con indentación por padre/hijo, selección múltiple con\n`Ctrl`/`Shift`, drag & drop para emparentar, doble clic/F2 para renombrar,\nmenú contextual: copiar, cortar, pegar, duplicar, renombrar, eliminar.\n\n## Inspector\n\nPanel derecho con secciones de componentes. Reordenables con drag & drop.\n\n## Herramientas de edición\n\n- Copy/cut/paste/duplicate/rename/delete (`Ctrl+C/X/V/D`, `F2`, Supr).\n- Crear objetos 3D y 2D desde menú.\n- Cambiar tipos de componentes desde el inspector.\n\n## Véase también\n\n- [Qué es KitsuEngine](kitsu.md)\n- [Render](render.md)\n- [Sistema UI](ui.md)\n"
  },
  "estado/estado": {
    "title": "Estado actual y limitaciones",
    "section": "estado",
    "order": 0,
    "markdown": "# Estado actual y limitaciones\n\n## Estado\n\n- Motor con prototipo avanzado: editor, render, UI, scripting, assets, runtime.\n\n## Limitaciones conocidas\n\n- Sin tests automatizados.\n- Editor con validación de componentes incompleta.\n- Materiales con solo slot 0.\n- Sin animación 2D ni tilemap.\n- Física 2D pendiente.\n\n## Roadmap\n\n- Validación editor de luces.\n- Animación 2D.\n- Tilemap.\n- Física 2D.\n\n## Véase también\n\n- [Arquitectura](arquitectura.md)\n- [Qué es KitsuEngine](kitsu.md)\n"
  },
  "inicio/build": {
    "title": "Compilar KitsuEngine",
    "section": "inicio",
    "order": 0,
    "markdown": "# Compilar KitsuEngine\n\n## Requisitos previos\n\n- CMake >= 3.16, Ninja.\n- Compilador C++20.\n- SDL2, GLEW, OpenGL 3.3, GLM.\n- Dear ImGui (vendorizado en `third_party/imgui`), EnTT (vendorizado en\n  `third_party/entt`), Lua (vendorizado en `third_party/lua`).\n\n## Comandos\n\n```bash\ncmake --preset linux-debug\ncmake --build --preset linux-debug\n./build/debug/kitsu\n```\n\nPara release:\n\n```bash\ncmake --preset linux-release\ncmake --build --preset linux-release\n```\n\n## Flujo de verificación\n\nLa verificación permitida en el repositorio se limita a la compilación; no se\nejecuta la aplicación sin permiso explícito del usuario.\n\n## Problemas habituales\n\n- Falta de OpenGL 3.3: instalar drivers con soporte.\n- Error de Dear ImGui: clonar la rama `docking` en `third_party/imgui`.\n- Error de EnTT: clonar la rama `v4.0.0` en `third_party/entt`.\n\n## Véase también\n\n- [Qué es KitsuEngine](kitsu.md)\n- [Requisitos](requisitos.md)\n"
  },
  "inicio/kitsu": {
    "title": "KitsuEngine",
    "section": "inicio",
    "order": 0,
    "markdown": "# KitsuEngine\n\n**KitsuEngine** es un motor 2D/3D para escritorio Linux en desarrollo, escrito en\nC++20 con SDL2, OpenGL 3.3 Core, GLEW, GLM, Dear ImGui, EnTT y Lua.\n\n## Qué incluye el motor\n\n- Editor con viewport 3D y modo 2D, jerarquía, inspector, explorador de assets,\n  temas, scripting y herramientas de edición.\n- Pipeline de render OpenGL con materiales, luces y sombras.\n- Sistema de Canvas, widgets de interfaz y temas tipo `.ktheme`.\n- Scripts Lua con sandbox y bindings sobre el ECS.\n\n## Estado actual\n\nEl motor está en fase de prototipo con muchas subsistemas funcionales: editor,\nrender, UI, scripting, assets y runtime.\n\n## Puerta de entrada\n\nLa puerta de entrada a la documentación completa está en la sección *Inicio* y el\níndice general en *Referencia*.\n\n## Siguiente paso\n\n- Compila el motor con `cmake --preset linux-debug` y `cmake --build --preset linux-debug`.\n- Abre el editor y crea un primer cubo desde `Crear > Objeto 3D > Cubo`.\n- Entra en la documentación del editor, las escenas y el scripting Lua.\n\n## Ejemplo mínimo\n\n```lua\nentity = {\n  find = function(name) return nil end,\n}\n```\n\n> Los snippets de ejemplo son ilustrativos; la API real se documenta en la\n> sección de scripting.\n\n---\n\n## Véase también\n\n- [Compilar](build.md)\n- [Requisitos](requisitos.md)\n- [Interfaz del editor](../editor/editor.md)\n- [Sistema UI](../ui/ui.md)\n"
  },
  "inicio/requisitos": {
    "title": "Requisitos",
    "section": "inicio",
    "order": 0,
    "markdown": "# Requisitos\n\n## Sistema\n\n- Linux (Debian/Ubuntu recomendado).\n- OpenGL 3.3 Core con driver acelerado.\n- SDL2, GLEW, GLU no requerido.\n\n## Dependencias del motor\n\n| Dependencia | Uso |\n|---|---|\n| SDL2 | Ventana, entrada, audio, eventos. |\n| GLEW | Carga de funciones OpenGL. |\n| GLM | Matemática (vec3, mat4, etc.). |\n| Dear ImGui | UI del editor (docking). |\n| EnTT | ECS. |\n| Lua 5.4 | Scripting (bindings C++/Lua). |\n\n## Editor\n\n- GCC/Clang con C++20.\n- Ninja.\n\n## Verificación\n\nNo hay tests automatizados del motor en este momento; la verificación es de\ncompilación y de uso manual.\n\n## Véase también\n\n- [Compilar](build.md)\n- [Qué es KitsuEngine](kitsu.md)\n"
  },
  "referencia/api": {
    "title": "Referencia rápida",
    "section": "referencia",
    "order": 0,
    "markdown": "# Referencia rápida\n\n## API Lua\n\n- Namespaces: `entity`, `transform`, `hierarchy`, `component`, `scene`,\n  `assets`, `storage`, `window`, `log`, `input`, `time`.\n- Bindings por componente para: transform, cámara, luz, malla, sprite, canvas,\n  widgets UI, visibilidad.\n- Ciclo de hooks: `on_create`, `on_update`, `on_destroy`.\n\nDetalles completos en [Scripting](scripting.md).\n\n## Componentes\n\n- Core: ID, Name, Transform, WorldTransform, Hierarchy, Visibility.\n- Render: MeshRenderer, MaterialSlot, MaterialComponent, SpriteRenderer.\n- Cámara y luz: CameraComponent, LightComponent.\n- UI: CanvasComponent, RectTransform, UIPanel, UIImage, UILabel, UIMask,\n  UIWidgetState, UIButton, UICheckbox, UIToggle, UISlider, UIProgressBar,\n  UICanvasGroup, UILayoutElement, UIScrollView, UIScrollbar, UIInputField,\n  UIDropdown, UITabBar, UITooltip, UIRadioGroup, LayoutGroup.\n- Script y editor: ScriptComponent, EditorInfo.\n\n## Project settings\n\n- General, Window, Quality, Rendering, Audio, Input, Physics, Runtime, Debug,\n  Assets, Export.\n\n## Formatos\n\n- Escenas: `.kscene`.\n- Materiales: `.kmat`.\n- Temas: `.ktheme`.\n- Assets: GUIDs y caché.\n- Paquetes de export: `.kpack`.\n\n## Véase también\n\n- [Arquitectura](arquitectura.md)\n- [Scripting](scripting.md)\n- [Render](render.md)\n"
  },
  "referencia/api_lua": {
    "title": "Referencia Lua",
    "section": "referencia",
    "order": 0,
    "markdown": "# Referencia Lua\n\n## Namespaces\n\n### `assets`\n\n| Función | Implementación |\n|---|---|\n| `exists` | `l_assets_exists` |\n| `read_text` | `l_assets_read_text` |\n| `resolve` | `l_assets_resolve` |\n\n### `component`\n\n| Función | Implementación |\n|---|---|\n| `add` | `l_component_add` |\n| `get` | `l_component_get` |\n| `has` | `l_component_has` |\n| `remove` | `l_component_remove` |\n| `set` | `l_component_set` |\n\n### `entity`\n\n| Función | Implementación |\n|---|---|\n| `create` | `l_entity_create` |\n| `destroy` | `l_entity_destroy` |\n| `find` | `l_entity_find` |\n| `find_all` | `l_entity_find_all` |\n| `find_by_id` | `l_entity_find_by_id` |\n| `get_name` | `l_entity_get_name` |\n| `id` | `l_entity_id` |\n| `name` | `l_entity_name` |\n| `set_name` | `l_entity_set_name` |\n| `valid` | `l_entity_valid` |\n\n### `hierarchy`\n\n| Función | Implementación |\n|---|---|\n| `get_children` | `l_hierarchy_get_children` |\n| `get_parent` | `l_hierarchy_get_parent` |\n| `is_ancestor` | `l_hierarchy_is_ancestor` |\n| `set_parent` | `l_hierarchy_set_parent` |\n\n### `input`\n\n| Función | Implementación |\n|---|---|\n| `action_down` | `l_input_action_down` |\n| `action_pressed` | `l_input_action_pressed` |\n| `action_released` | `l_input_action_released` |\n| `axis` | `l_input_axis` |\n\n### `log`\n\n| Función | Implementación |\n|---|---|\n| `error` | `l_log_error` |\n| `info` | `l_log_info` |\n| `warn` | `l_log_warn` |\n\n### `scene`\n\n| Función | Implementación |\n|---|---|\n| `current` | `l_scene_current` |\n| `load` | `l_scene_load` |\n| `reload` | `l_scene_reload` |\n\n### `storage`\n\n| Función | Implementación |\n|---|---|\n| `exists` | `l_storage_exists` |\n| `read` | `l_storage_read` |\n| `remove` | `l_storage_remove` |\n| `write` | `l_storage_write` |\n\n### `time`\n\n| Función | Implementación |\n|---|---|\n| `dt` | `l_time_dt` |\n\n### `transform`\n\n| Función | Implementación |\n|---|---|\n| `get_position` | `l_transform_get_position` |\n| `get_scale` | `l_transform_get_scale` |\n| `set_position` | `l_transform_set_position` |\n| `set_scale` | `l_transform_set_scale` |\n| `translate` | `l_transform_translate` |\n\n### `window`\n\n| Función | Implementación |\n|---|---|\n| `get_fullscreen` | `l_window_get_fullscreen` |\n| `get_size` | `l_window_get_size` |\n| `get_vsync` | `l_window_get_vsync` |\n| `quit` | `l_window_quit` |\n| `set_fullscreen` | `l_window_set_fullscreen` |\n| `set_size` | `l_window_set_size` |\n| `set_vsync` | `l_window_set_vsync` |\n"
  },
  "referencia/componentes": {
    "title": "Componentes",
    "section": "referencia",
    "order": 0,
    "markdown": "# Componentes\n\n## `CameraComponent`\n\n| Campo | Tipo |\n|---|---|\n\n## `CanvasComponent`\n\n| Campo | Tipo |\n|---|---|\n| `referenceResolution` | Vec2 |\n| `targetCamera` | UUID |\n| `backgroundColor` | Vec4 |\n\n## `EditorInfo`\n\n| Campo | Tipo |\n|---|---|\n\n## `GuiComponent`\n\n| Campo | Tipo |\n|---|---|\n| `color` | Vec4 |\n\n## `Hierarchy`\n\n| Campo | Tipo |\n|---|---|\n\n## `ID`\n\n| Campo | Tipo |\n|---|---|\n| `value` | UUID |\n\n## `LayoutGroup`\n\n| Campo | Tipo |\n|---|---|\n| `cellSize` | Vec2 |\n| `align` | Vec2 |\n\n## `LightComponent`\n\n| Campo | Tipo |\n|---|---|\n| `color` | Vec3 |\n\n## `MaterialComponent`\n\n| Campo | Tipo |\n|---|---|\n\n## `MaterialSlot`\n\n| Campo | Tipo |\n|---|---|\n| `data` | MaterialData |\n\n## `MeshRenderer`\n\n| Campo | Tipo |\n|---|---|\n| `baseColor` | Vec4 |\n\n## `Name`\n\n| Campo | Tipo |\n|---|---|\n\n## `RectTransform`\n\n| Campo | Tipo |\n|---|---|\n| `anchorMin` | Vec2 |\n| `anchorMax` | Vec2 |\n| `pivot` | Vec2 |\n| `anchoredPosition` | Vec2 |\n| `sizeDelta` | Vec2 |\n\n## `ScriptComponent`\n\n| Campo | Tipo |\n|---|---|\n\n## `SpriteRenderer`\n\n| Campo | Tipo |\n|---|---|\n| `color` | Vec4 |\n| `size` | Vec2 |\n| `pivot` | Vec2 |\n\n## `Transform`\n\n| Campo | Tipo |\n|---|---|\n| `position` | Vec3 |\n| `rotation` | Quat |\n| `scale` | Vec3 |\n\n## `UIButton`\n\n| Campo | Tipo |\n|---|---|\n| `normal` | UISprite |\n| `hovered` | UISprite |\n| `pressed` | UISprite |\n| `disabled` | UISprite |\n| `textColor` | Vec4 |\n| `state` | UIWidgetState |\n\n## `UICanvasGroup`\n\n| Campo | Tipo |\n|---|---|\n\n## `UICheckbox`\n\n| Campo | Tipo |\n|---|---|\n| `textColor` | Vec4 |\n| `boxColor` | Vec4 |\n| `borderColor` | Vec4 |\n| `checkColor` | Vec4 |\n| `state` | UIWidgetState |\n\n## `UIDropdown`\n\n| Campo | Tipo |\n|---|---|\n| `backgroundColor` | Vec4 |\n| `textColor` | Vec4 |\n| `highlightColor` | Vec4 |\n| `state` | UIWidgetState |\n\n## `UIImage`\n\n| Campo | Tipo |\n|---|---|\n| `sprite` | UISprite |\n\n## `UIInputField`\n\n| Campo | Tipo |\n|---|---|\n| `textColor` | Vec4 |\n| `placeholderColor` | Vec4 |\n| `backgroundColor` | Vec4 |\n| `borderColor` | Vec4 |\n| `caretColor` | Vec4 |\n| `state` | UIWidgetState |\n\n## `UILabel`\n\n| Campo | Tipo |\n|---|---|\n| `text` | UITextStyle |\n\n## `UILayoutElement`\n\n| Campo | Tipo |\n|---|---|\n| `minSize` | Vec2 |\n| `preferredSize` | Vec2 |\n\n## `UIMask`\n\n| Campo | Tipo |\n|---|---|\n\n## `UIPanel`\n\n| Campo | Tipo |\n|---|---|\n| `background` | UISprite |\n| `borderColor` | Vec4 |\n| `shadowOffset` | Vec2 |\n| `shadowColor` | Vec4 |\n\n## `UIProgressBar`\n\n| Campo | Tipo |\n|---|---|\n| `background` | UISprite |\n| `fill` | UISprite |\n| `backgroundColor` | Vec4 |\n| `fillColor` | Vec4 |\n\n## `UIRadioGroup`\n\n| Campo | Tipo |\n|---|---|\n| `textColor` | Vec4 |\n| `markColor` | Vec4 |\n| `state` | UIWidgetState |\n\n## `UIScrollView`\n\n| Campo | Tipo |\n|---|---|\n| `scrollPosition` | Vec2 |\n| `contentSize` | Vec2 |\n| `state` | UIWidgetState |\n\n## `UIScrollbar`\n\n| Campo | Tipo |\n|---|---|\n| `trackColor` | Vec4 |\n| `handleColor` | Vec4 |\n| `handleHoverColor` | Vec4 |\n| `state` | UIWidgetState |\n\n## `UISlider`\n\n| Campo | Tipo |\n|---|---|\n| `trackColor` | Vec4 |\n| `fillColor` | Vec4 |\n| `handleColor` | Vec4 |\n| `state` | UIWidgetState |\n\n## `UITabBar`\n\n| Campo | Tipo |\n|---|---|\n| `backgroundColor` | Vec4 |\n| `selectedColor` | Vec4 |\n| `textColor` | Vec4 |\n| `state` | UIWidgetState |\n\n## `UIToggle`\n\n| Campo | Tipo |\n|---|---|\n| `trackOn` | Vec4 |\n| `trackOff` | Vec4 |\n| `knobColor` | Vec4 |\n| `state` | UIWidgetState |\n\n## `UITooltip`\n\n| Campo | Tipo |\n|---|---|\n| `backgroundColor` | Vec4 |\n| `textColor` | Vec4 |\n| `padding` | Vec2 |\n\n## `UIWidgetState`\n\n| Campo | Tipo |\n|---|---|\n\n## `Visibility`\n\n| Campo | Tipo |\n|---|---|\n\n## `WorldTransform`\n\n| Campo | Tipo |\n|---|---|\n| `matrix` | Mat4 |\n"
  },
  "render/render": {
    "title": "Render",
    "section": "render",
    "order": 0,
    "markdown": "# Render\n\n## Pipeline de render\n\nEl motor renderiza con OpenGL 3.3 Core en un único pase fullscreen para el\nviewport 2D y pases separados para escena y UI según el subsistema.\n\n- Escena 3D: `MeshRenderer` + material + luces.\n- Sprites 2D: `SpriteRenderer` con layers y sorting.\n- UI: `Canvas` + `RectTransform` + widgets, con atlas de textura y SDF.\n\n## Materiales\n\n- Asset `.kmat` con `MaterialComponent` y slots.\n- Compatibilidad con `baseColor` para el slot base.\n- Opciones avanzadas: culling, blending, depth, render queue, opaco/cutout/transparente.\n\n## Luces y sombras\n\n- Luz direccional, puntual y de spot.\n- Atenuación por rango y contribución de intensidad/color.\n- Cono de spot con inner/outer cutoff.\n- Sombras: depth maps por tipo, PCF, bias, normal bias, fuerza, suavidad,\n  resolución, near/far.\n\n## Sprites\n\n- Tamaño, pivote, flip, filtro, wrap, layer y order.\n- Sorting por capas.\n\n## UI renderizada\n\n- Atlas de fuentes y texturas.\n- Draw batches jerárquico.\n- 9-slice, tiled, filled.\n- Scissor masks y alpha de canvas groups.\n\n## Calidad\n\n- MSAA, VSync, FPS limit, render scale, texture quality, anisotropic filtering.\n\n## Véase también\n\n- [Sistema UI](ui.md)\n- [Qué es KitsuEngine](kitsu.md)\n"
  },
  "runtime/runtime": {
    "title": "Runtime y export",
    "section": "runtime",
    "order": 0,
    "markdown": "# Runtime y export\n\n## Binarios\n\n- `kitsu-runtime`: runtime interno.\n- `kitsu-player`: jugador/export.\n\n## Flujo\n\n- Escena cargada desde project settings o entrada.\n- Loop de runtime con input, script, UI, render y ventana.\n- Export: settings de build, pack, cifrado.\n\n## Diferencias con el editor\n\n- Editor: edición, vista Juego con UI, preview.\n- Runtime: juego real, ventana, pausas, fullscreen, VSync.\n\n## Véase también\n\n- [Configuración](configuracion.md)\n- [KitsuEngine](kitsu.md)\n"
  },
  "scripting/scripting": {
    "title": "Scripting Lua",
    "section": "scripting",
    "order": 0,
    "markdown": "# Scripting Lua\n\n## Ciclo de vida\n\nPor script component: `on_create`, `on_update`, `on_destroy`; con estados\nenabled/desabled que disparan los hooks correspondientes.\n\n## API globales\n\n- `entity`: `find`, `find_all`, `find_by_id`, `valid`, `create`, `destroy`,\n  `set_name`.\n- `transform`: posición, escala, rotación y `translate`.\n- `hierarchy`: `get_parent`, `set_parent`, `get_children`, `is_ancestor`.\n- `component`: `has`, `get`, `set`, `add`, `remove`.\n- `scene`: `load`, `reload`, `current`.\n- `assets`: `exists`, `read_text`, `resolve`.\n- `storage`: `read`, `write`, `exists`, `remove`.\n- `window`: `set_fullscreen`, `get_fullscreen`, `set_vsync`, `get_vsync`,\n  `set_size`, `get_size`, `quit`.\n- `log`: `info`, `warn`, `error`.\n- `input`: acciones, ejes, gamepad.\n- `time`: tiempo y delta.\n\n## Bindings por componente\n\nCada componente tiene campos accesibles: `Transform`,\n`MeshRenderer`, `SpriteRenderer`, `Camera`, `Light`, `Canvas`, `RectTransform`,\nwidgets UI, `Visibility`, etc.\n\n## Sandbox\n\n- Se retiran `os`, `io`, `package`, `dofile`, `loadfile`, `require`, `debug`.\n- Permite Lua embebido con bindings C++.\n\n## Depuración\n\n- Logs de script y salida del runtime.\n- Errores en hooks se propagan al log del engine.\n\n## Véase también\n\n- [Sistema UI](ui.md)\n- [Interfaz del editor](editor/editor.md)\n- [KitsuEngine](kitsu.md)\n"
  },
  "tutoriales/tutorial": {
    "title": "Tutorial: proyecto Test",
    "section": "tutoriales",
    "order": 0,
    "markdown": "# Tutorial: proyecto Test\n\n## Qué es\n\nEl proyecto `KitsuProjects/Test` es el escenario de demostración del sistema de\nUI y del gameplay.\n\n## Secciones\n\n- Menú principal: panel con botones Jugar, Mejores puntuaciones, Opciones, Salir.\n- Leaderboard: tabla con storage, scroll, limpiar.\n- Opciones gráficas: sombras, calidad, FOV, canvas, pixel perfect, VSync, fullscreen.\n- Opciones de juego: tablero, velocidad, celda.\n- Partida: HUD, pausa, game over, puntuación.\n\n## Véase también\n\n- [Sistema UI](ui.md)\n- [Scripting](scripting.md)\n"
  },
  "ui/ui": {
    "title": "Sistema UI",
    "section": "ui",
    "order": 0,
    "markdown": "# Sistema UI\n\n## Canvas\n\nEl motor implementa un sistema de UI basado en ECS con `CanvasComponent` y\n`RectTransform`.\n\n### Modos de canvas\n\n- Screen Space Overlay.\n- Screen Space Camera.\n- World Space.\n\n### CanvasScaler\n\n- Constant Pixel Size.\n- Scale With Screen Size (con `MatchWidthOrHeight` y `Expand`/`Shrink`).\n- Constant Physical Size (DPI y unidades físicas).\n\n<svg class=\"diagram\" width=\"480\" height=\"250\" viewBox=\"0 0 480 250\" xmlns=\"http://www.w3.org/2000/svg\" font-family=\"Roboto, sans-serif\">\n  <rect x=\"0\" y=\"0\" width=\"480\" height=\"250\" rx=\"12\" fill=\"#14161b\" stroke=\"#33364b\"/>\n  <text x=\"16\" y=\"30\" font-size=\"16\" font-weight=\"bold\" fill=\"#e8ebef\">Canvas</text>\n  <rect x=\"16\" y=\"64\" width=\"150\" height=\"64\" rx=\"8\" fill=\"#1a1c22\" stroke=\"#33364b\"/>\n  <text x=\"24\" y=\"86\" font-size=\"12\" font-weight=\"bold\" fill=\"#e8ebef\">Render Mode</text>\n  <text x=\"24\" y=\"104\" font-size=\"11\" fill=\"#99a0ab\">Overlay / Camera / World</text>\n  <rect x=\"186\" y=\"64\" width=\"150\" height=\"64\" rx=\"8\" fill=\"#1a1c22\" stroke=\"#33364b\"/>\n  <text x=\"194\" y=\"86\" font-size=\"12\" font-weight=\"bold\" fill=\"#e8ebef\">Scaler</text>\n  <text x=\"194\" y=\"104\" font-size=\"11\" fill=\"#99a0ab\">Constant / Scale / Physical</text>\n  <rect x=\"356\" y=\"64\" width=\"108\" height=\"64\" rx=\"8\" fill=\"#1a1c22\" stroke=\"#33364b\"/>\n  <text x=\"362\" y=\"86\" font-size=\"12\" font-weight=\"bold\" fill=\"#e8ebef\">Reference</text>\n  <text x=\"362\" y=\"104\" font-size=\"11\" fill=\"#99a0ab\">1920 x 1080</text>\n</svg>\n\n## Widgets\n\n- UIPanel, UIImage, UILabel, UIMask, UIButton, UICheckbox, UIToggle, UISlider,\n  UIProgressBar, UICanvasGroup, UILayoutElement, UIScrollView, UIScrollbar,\n  UIInputField, UIDropdown, UITabBar, UITooltip, UIRadioGroup.\n- LayoutGroup con distribución horizontal, vertical, grilla y márgenes.\n\n<svg class=\"diagram\" width=\"480\" height=\"250\" viewBox=\"0 0 480 250\" xmlns=\"http://www.w3.org/2000/svg\" font-family=\"Roboto, sans-serif\">\n  <rect x=\"0\" y=\"0\" width=\"480\" height=\"250\" rx=\"12\" fill=\"#14161b\" stroke=\"#33364b\"/>\n  <text x=\"16\" y=\"30\" font-size=\"16\" font-weight=\"bold\" fill=\"#e8ebef\">RectTransform</text>\n  <rect x=\"16\" y=\"66\" width=\"180\" height=\"110\" rx=\"8\" fill=\"#0e1015\" stroke=\"#33364b\"/>\n  <text x=\"26\" y=\"88\" font-size=\"12\" font-weight=\"bold\" fill=\"#e8ebef\">Padre (canvas)</text>\n  <text x=\"26\" y=\"106\" font-size=\"11\" fill=\"#99a0ab\">anchorMin = (0, 0)</text>\n  <text x=\"26\" y=\"120\" font-size=\"11\" fill=\"#99a0ab\">anchorMax = (1, 1)</text>\n  <rect x=\"40\" y=\"130\" width=\"60\" height=\"40\" rx=\"6\" fill=\"#e8873b\" fill-opacity=\"0.35\" stroke=\"#e8873b\"/>\n  <text x=\"60\" y=\"155\" font-size=\"11\" fill=\"#e8ebef\" text-anchor=\"middle\">Widget</text>\n  <rect x=\"200\" y=\"66\" width=\"200\" height=\"110\" rx=\"8\" fill=\"#1a1c22\" stroke=\"#e8873b\"/>\n  <text x=\"212\" y=\"88\" font-size=\"12\" font-weight=\"bold\" fill=\"#e8ebef\">Hija</text>\n  <text x=\"212\" y=\"106\" font-size=\"11\" fill=\"#99a0ab\">anchorMin = (0.5, 0.5)</text>\n  <text x=\"212\" y=\"120\" font-size=\"11\" fill=\"#99a0ab\">anchorMax = (0.5, 0.5)</text>\n  <text x=\"212\" y=\"134\" font-size=\"11\" fill=\"#99a0ab\">pivot = (0.5, 0.5)</text>\n  <text x=\"212\" y=\"148\" font-size=\"11\" fill=\"#99a0ab\">offset = (0, 0)</text>\n  <text x=\"212\" y=\"170\" font-size=\"11\" fill=\"#99a0ab\">sizeDelta = (200, 100)</text>\n</svg>\n\n<svg class=\"diagram\" width=\"480\" height=\"250\" viewBox=\"0 0 480 250\" xmlns=\"http://www.w3.org/2000/svg\" font-family=\"Roboto, sans-serif\">\n  <rect x=\"0\" y=\"0\" width=\"480\" height=\"250\" rx=\"12\" fill=\"#14161b\" stroke=\"#33364b\"/>\n  <text x=\"16\" y=\"30\" font-size=\"16\" font-weight=\"bold\" fill=\"#e8ebef\">LayoutGroup</text>\n  <rect x=\"16\" y=\"60\" width=\"180\" height=\"60\" rx=\"8\" fill=\"#1a1c22\" stroke=\"#33364b\"/>\n  <text x=\"26\" y=\"86\" font-size=\"12\" font-weight=\"bold\" fill=\"#e8ebef\">HBox</text>\n  <text x=\"26\" y=\"104\" font-size=\"11\" fill=\"#99a0ab\">fila horizontal</text>\n  <rect x=\"206\" y=\"60\" width=\"180\" height=\"60\" rx=\"8\" fill=\"#1a1c22\" stroke=\"#33364b\"/>\n  <text x=\"216\" y=\"86\" font-size=\"12\" font-weight=\"bold\" fill=\"#e8ebef\">VBox</text>\n  <text x=\"216\" y=\"104\" font-size=\"11\" fill=\"#99a0ab\">columna vertical</text>\n  <rect x=\"16\" y=\"140\" width=\"180\" height=\"60\" rx=\"8\" fill=\"#1a1c22\" stroke=\"#33364b\"/>\n  <text x=\"26\" y=\"166\" font-size=\"12\" font-weight=\"bold\" fill=\"#e8ebef\">Grid</text>\n  <text x=\"26\" y=\"184\" font-size=\"11\" fill=\"#99a0ab\">celdas</text>\n  <rect x=\"206\" y=\"140\" width=\"180\" height=\"60\" rx=\"8\" fill=\"#1a1c22\" stroke=\"#33364b\"/>\n  <text x=\"216\" y=\"166\" font-size=\"12\" font-weight=\"bold\" fill=\"#e8ebef\">Margin</text>\n  <text x=\"216\" y=\"184\" font-size=\"11\" fill=\"#99a0ab\">padding interno</text>\n</svg>\n\n## Tema\n\n- Tema editable tipo `.ktheme`.\n- Tema por canvas con fallback al tema integrado.\n- Fuente por defecto Roboto Medium.\n\n## Véase también\n\n- [Interfaz del editor](editor.md)\n- [Qué es KitsuEngine](kitsu.md)\n"
  }
};
window.KITSU_NAV = [
  {
    "section": "arquitectura",
    "items": [
      {
        "key": "arquitectura/arquitectura",
        "title": "Arquitectura"
      }
    ]
  },
  {
    "section": "assets",
    "items": [
      {
        "key": "assets/assets",
        "title": "Assets"
      }
    ]
  },
  {
    "section": "configuracion",
    "items": [
      {
        "key": "configuracion/configuracion",
        "title": "Configuración"
      }
    ]
  },
  {
    "section": "editor",
    "items": [
      {
        "key": "editor/editor",
        "title": "Interfaz del editor"
      }
    ]
  },
  {
    "section": "estado",
    "items": [
      {
        "key": "estado/estado",
        "title": "Estado actual y limitaciones"
      }
    ]
  },
  {
    "section": "inicio",
    "items": [
      {
        "key": "inicio/build",
        "title": "Compilar KitsuEngine"
      },
      {
        "key": "inicio/kitsu",
        "title": "KitsuEngine"
      },
      {
        "key": "inicio/requisitos",
        "title": "Requisitos"
      }
    ]
  },
  {
    "section": "referencia",
    "items": [
      {
        "key": "referencia/api",
        "title": "Referencia rápida"
      },
      {
        "key": "referencia/api_lua",
        "title": "Referencia Lua"
      },
      {
        "key": "referencia/componentes",
        "title": "Componentes"
      }
    ]
  },
  {
    "section": "render",
    "items": [
      {
        "key": "render/render",
        "title": "Render"
      }
    ]
  },
  {
    "section": "runtime",
    "items": [
      {
        "key": "runtime/runtime",
        "title": "Runtime y export"
      }
    ]
  },
  {
    "section": "scripting",
    "items": [
      {
        "key": "scripting/scripting",
        "title": "Scripting Lua"
      }
    ]
  },
  {
    "section": "tutoriales",
    "items": [
      {
        "key": "tutoriales/tutorial",
        "title": "Tutorial: proyecto Test"
      }
    ]
  },
  {
    "section": "ui",
    "items": [
      {
        "key": "ui/ui",
        "title": "Sistema UI"
      }
    ]
  }
];
