# KitsuEngine — instrucciones del proyecto

## Reglas obligatorias

1. **No abrir/ejecutar la aplicación sin permiso explícito del usuario.**
   Incluye `./build/*/kitsu`, cualquier binario del motor, scripts que abran la
   ventana, capturas de pantalla y eventos X11/entrada simulada.

2. **No descargar nada sin permiso explícito.**
   Incluye `git clone`, submódulos, `FetchContent`, `curl`/`wget`, `apt`, `pip`,
   assets, modelos, texturas y herramientas. Si hace falta una dependencia:
   explicar qué es, versión, tamaño y por qué, y esperar aprobación.

3. **Parar en cuanto compile.**
   Si la compilación termina correctamente, no ejecutar la app, no hacer pruebas
   manuales, no tomar capturas y no empezar el siguiente hito. Resumir el cambio
   y dejar que el usuario pruebe por su cuenta.

4. **Clonar repositorios siempre con profundidad 1.**
   `git clone --depth 1 --single-branch <url>`. Nunca clones completos salvo
   petición explícita.

5. **No hacer `git commit`, `push` ni cambiar de rama sin petición explícita.**

6. **No instalar paquetes del sistema sin permiso.** Verificar primero si la
   dependencia ya existe (`pkg-config`, `find_package`, headers del sistema).

## Contexto técnico

- C++20 con estilo C: `namespace kitsu`, `snake_case` para funciones,
  `PascalCase` para tipos, `u8/u32/f32` de `core/types.h`.
- `-fno-exceptions -fno-rtti` en el código del motor.
- SDL2 + OpenGL 3.3 Core + GLEW + GLM.
- CMake + Ninja con presets (`linux-debug`, `linux-release`).
- Render del viewport en un solo pase fullscreen; grid infinito por shader.
- Assets y shaders en `assets/`; se copian junto al ejecutable en build.

## Build y verificación

```bash
cmake --preset linux-debug
cmake --build --preset linux-debug
```

La verificación permitida por defecto es **solo compilar**. Ejecutar,
testear o capturar requiere permiso previo del usuario.
