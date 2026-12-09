# Compilar KitsuEngine

## Requisitos previos

- CMake >= 3.16, Ninja.
- Compilador C++20.
- SDL2, GLEW, OpenGL 3.3, GLM.
- Dear ImGui (vendorizado en `third_party/imgui`), EnTT (vendorizado en
  `third_party/entt`), Lua (vendorizado en `third_party/lua`).

## Comandos

```bash
cmake --preset linux-debug
cmake --build --preset linux-debug
./build/debug/kitsu
```

Para release:

```bash
cmake --preset linux-release
cmake --build --preset linux-release
```

## Flujo de verificación

La verificación permitida en el repositorio se limita a la compilación; no se
ejecuta la aplicación sin permiso explícito del usuario.

## Problemas habituales

- Falta de OpenGL 3.3: instalar drivers con soporte.
- Error de Dear ImGui: clonar la rama `docking` en `third_party/imgui`.
- Error de EnTT: clonar la rama `v4.0.0` en `third_party/entt`.

## Véase también

- [Qué es KitsuEngine](kitsu.md)
- [Requisitos](requisitos.md)
