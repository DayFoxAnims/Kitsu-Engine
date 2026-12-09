# Referencia rápida

## API Lua

- Namespaces: `entity`, `transform`, `hierarchy`, `component`, `scene`,
  `assets`, `storage`, `window`, `log`, `input`, `time`.
- Bindings por componente para: transform, cámara, luz, malla, sprite, canvas,
  widgets UI, visibilidad.
- Ciclo de hooks: `on_create`, `on_update`, `on_destroy`.

Detalles completos en [Scripting](scripting.md).

## Componentes

- Core: ID, Name, Transform, WorldTransform, Hierarchy, Visibility.
- Render: MeshRenderer, MaterialSlot, MaterialComponent, SpriteRenderer.
- Cámara y luz: CameraComponent, LightComponent.
- UI: CanvasComponent, RectTransform, UIPanel, UIImage, UILabel, UIMask,
  UIWidgetState, UIButton, UICheckbox, UIToggle, UISlider, UIProgressBar,
  UICanvasGroup, UILayoutElement, UIScrollView, UIScrollbar, UIInputField,
  UIDropdown, UITabBar, UITooltip, UIRadioGroup, LayoutGroup.
- Script y editor: ScriptComponent, EditorInfo.

## Project settings

- General, Window, Quality, Rendering, Audio, Input, Physics, Runtime, Debug,
  Assets, Export.

## Formatos

- Escenas: `.kscene`.
- Materiales: `.kmat`.
- Temas: `.ktheme`.
- Assets: GUIDs y caché.
- Paquetes de export: `.kpack`.

## Véase también

- [Arquitectura](arquitectura.md)
- [Scripting](scripting.md)
- [Render](render.md)
