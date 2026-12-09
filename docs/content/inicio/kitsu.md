# KitsuEngine

**KitsuEngine** es un motor 2D/3D para escritorio Linux en desarrollo, escrito en
C++20 con SDL2, OpenGL 3.3 Core, GLEW, GLM, Dear ImGui, EnTT y Lua.

## Qué incluye el motor

- Editor con viewport 3D y modo 2D, jerarquía, inspector, explorador de assets,
  temas, scripting y herramientas de edición.
- Pipeline de render OpenGL con materiales, luces y sombras.
- Sistema de Canvas, widgets de interfaz y temas tipo `.ktheme`.
- Scripts Lua con sandbox y bindings sobre el ECS.

## Estado actual

El motor está en fase de prototipo con muchas subsistemas funcionales: editor,
render, UI, scripting, assets y runtime.

## Puerta de entrada

La puerta de entrada a la documentación completa está en la sección *Inicio* y el
índice general en *Referencia*.

## Siguiente paso

- Compila el motor con `cmake --preset linux-debug` y `cmake --build --preset linux-debug`.
- Abre el editor y crea un primer cubo desde `Crear > Objeto 3D > Cubo`.
- Entra en la documentación del editor, las escenas y el scripting Lua.

## Ejemplo mínimo

```lua
entity = {
  find = function(name) return nil end,
}
```

> Los snippets de ejemplo son ilustrativos; la API real se documenta en la
> sección de scripting.

---

## Véase también

- [Compilar](build.md)
- [Requisitos](requisitos.md)
- [Interfaz del editor](../editor/editor.md)
- [Sistema UI](../ui/ui.md)
