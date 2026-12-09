# Requisitos

## Sistema

- Linux (Debian/Ubuntu recomendado).
- OpenGL 3.3 Core con driver acelerado.
- SDL2, GLEW, GLU no requerido.

## Dependencias del motor

| Dependencia | Uso |
|---|---|
| SDL2 | Ventana, entrada, audio, eventos. |
| GLEW | Carga de funciones OpenGL. |
| GLM | Matemática (vec3, mat4, etc.). |
| Dear ImGui | UI del editor (docking). |
| EnTT | ECS. |
| Lua 5.4 | Scripting (bindings C++/Lua). |

## Editor

- GCC/Clang con C++20.
- Ninja.

## Verificación

No hay tests automatizados del motor en este momento; la verificación es de
compilación y de uso manual.

## Véase también

- [Compilar](build.md)
- [Qué es KitsuEngine](kitsu.md)
