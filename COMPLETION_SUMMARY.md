# KitsuEngine — Completado: Luces y Primitivas de Mesh

## Estado
✅ Tarea completada. Build `cmake --build --preset linux-debug` con 0 errores. Runtime ejecuta correctamente.

## Qué se implementó

### 1. Nuevas primitivas de malla (`PrimitiveMesh`)
- **Enum** en `src/scene/components.h`: Cube=0, Sphere=1, Plane=2, Cylinder=3, Cone=4, Capsule=5, Torus=6, Count=7
- **6 nuevas funciones** en `src/gfx/mesh.cpp` generando buffers VAO/VBO/ÉBO GPU completos con vértices, normales y UVs:
  - `mesh_create_sphere()` — 32 stacks × 48 sectores
  - `mesh_create_plane()` — cuadrilátero unitario en Y-up
  - `mesh_create_cylinder()` — pared + 2 tapas
  - `mesh_create_cone()` — pared lateral + tapa base
  - `mesh_create_capsule()` — hemisferio + cilindro + hemisferio
  - `mesh_create_torus()` — superficie anular con segments de tubo

### 2. Iluminación Point/Spot multi-luz en shader
- **`assets/shaders/material.frag`**: Shader PBR con acumulación de hasta 8 luces
  - `u_lightCount`: número actual de luces
  - `u_lightType[]`: 0=Direccional, 1=Point, 2=Spot
  - `u_lightPosition[]`, `u_lightDirection[]`: posiciones y direcciones
  - `u_lightRange[]`: rango de atenuación (Point)
  - `u_lightSpotInner[]`, `u_lightSpotOuter[]`: conos inner/outer (Spot)
  - Atenuación Point: `(1/d²) × (1 - d/range)`
  - Spot: `smoothstep(cos(outer), cos(inner), dot(-L, normalize(dir)))`

### 3. Renderer multi-luz
- **`src/gfx/scene_renderer.h`**: `MaterialUniforms` con `u_lightCount`, arrays de uniforms de luz; `GpuLight` struct; funciones `collect_lights()` y `upload_lights()`
- **`src/gfx/scene_renderer.cpp`**:
  - `collect_lights()`: itera `LightComponent + WorldTransform + Visibility`, filtra `visible`, ordena por tipo (dir > point > spot), fallback luz direccional si ninguna
  - `upload_lights()`: sube todos los uniformes de luz a GPU con `glUniform1iv`, `glUniform3fv`, `glUniform1fv`
  - Cada entidad MeshRenderer dibuja su `primitiveMeshes[primitiveIndex]`
  - `primitiveMeshes[]` array con todas las 7 mallas (índice por `PrimitiveMesh`)

### 4. Flujo de trabajo en editor
- Menú **"Crear > Objeto 3D"** con todas las 7 opciones
- Inspector **MeshRenderer** con `ImGui::BeginCombo` para cambiar primitiva de entidad(s) seleccionada(s)
- Muestra "Mixta" cuando hay tipos diferentes en la selección

### 5. Flujo de trabajo en scripting
- `ScriptSystem` ya lee/escribe `LightComponent` type, intensity, range, spotInner/outer (serialización JSON/.kscene)
- `ScriptComponent.primitive` mapeado como número entero Lua

## Build
```
cmake --build --preset linux-debug
```
- 0 errores de compilación
- 1 warning preexistente `read_stamp` sin usar en `build_exporter.cpp`
- Varios warnings de sombra/indicación de `if` en scripting (preexistentes)

## Ejecutable
- `./build/debug/kitsu-runtime`: inicia ventana, carga shaders, escena y scripts
- `./build/debug/kitsu-player`: mismo comportamiento