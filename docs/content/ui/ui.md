# Sistema UI

## Canvas

El motor implementa un sistema de UI basado en ECS con `CanvasComponent` y
`RectTransform`.

### Modos de canvas

- Screen Space Overlay.
- Screen Space Camera.
- World Space.

### CanvasScaler

- Constant Pixel Size.
- Scale With Screen Size (con `MatchWidthOrHeight` y `Expand`/`Shrink`).
- Constant Physical Size (DPI y unidades físicas).

<svg class="diagram" width="480" height="250" viewBox="0 0 480 250" xmlns="http://www.w3.org/2000/svg" font-family="Roboto, sans-serif">
  <rect x="0" y="0" width="480" height="250" rx="12" fill="#14161b" stroke="#33364b"/>
  <text x="16" y="30" font-size="16" font-weight="bold" fill="#e8ebef">Canvas</text>
  <rect x="16" y="64" width="150" height="64" rx="8" fill="#1a1c22" stroke="#33364b"/>
  <text x="24" y="86" font-size="12" font-weight="bold" fill="#e8ebef">Render Mode</text>
  <text x="24" y="104" font-size="11" fill="#99a0ab">Overlay / Camera / World</text>
  <rect x="186" y="64" width="150" height="64" rx="8" fill="#1a1c22" stroke="#33364b"/>
  <text x="194" y="86" font-size="12" font-weight="bold" fill="#e8ebef">Scaler</text>
  <text x="194" y="104" font-size="11" fill="#99a0ab">Constant / Scale / Physical</text>
  <rect x="356" y="64" width="108" height="64" rx="8" fill="#1a1c22" stroke="#33364b"/>
  <text x="362" y="86" font-size="12" font-weight="bold" fill="#e8ebef">Reference</text>
  <text x="362" y="104" font-size="11" fill="#99a0ab">1920 x 1080</text>
</svg>

## Widgets

- UIPanel, UIImage, UILabel, UIMask, UIButton, UICheckbox, UIToggle, UISlider,
  UIProgressBar, UICanvasGroup, UILayoutElement, UIScrollView, UIScrollbar,
  UIInputField, UIDropdown, UITabBar, UITooltip, UIRadioGroup.
- LayoutGroup con distribución horizontal, vertical, grilla y márgenes.

<svg class="diagram" width="480" height="250" viewBox="0 0 480 250" xmlns="http://www.w3.org/2000/svg" font-family="Roboto, sans-serif">
  <rect x="0" y="0" width="480" height="250" rx="12" fill="#14161b" stroke="#33364b"/>
  <text x="16" y="30" font-size="16" font-weight="bold" fill="#e8ebef">RectTransform</text>
  <rect x="16" y="66" width="180" height="110" rx="8" fill="#0e1015" stroke="#33364b"/>
  <text x="26" y="88" font-size="12" font-weight="bold" fill="#e8ebef">Padre (canvas)</text>
  <text x="26" y="106" font-size="11" fill="#99a0ab">anchorMin = (0, 0)</text>
  <text x="26" y="120" font-size="11" fill="#99a0ab">anchorMax = (1, 1)</text>
  <rect x="40" y="130" width="60" height="40" rx="6" fill="#e8873b" fill-opacity="0.35" stroke="#e8873b"/>
  <text x="60" y="155" font-size="11" fill="#e8ebef" text-anchor="middle">Widget</text>
  <rect x="200" y="66" width="200" height="110" rx="8" fill="#1a1c22" stroke="#e8873b"/>
  <text x="212" y="88" font-size="12" font-weight="bold" fill="#e8ebef">Hija</text>
  <text x="212" y="106" font-size="11" fill="#99a0ab">anchorMin = (0.5, 0.5)</text>
  <text x="212" y="120" font-size="11" fill="#99a0ab">anchorMax = (0.5, 0.5)</text>
  <text x="212" y="134" font-size="11" fill="#99a0ab">pivot = (0.5, 0.5)</text>
  <text x="212" y="148" font-size="11" fill="#99a0ab">offset = (0, 0)</text>
  <text x="212" y="170" font-size="11" fill="#99a0ab">sizeDelta = (200, 100)</text>
</svg>

<svg class="diagram" width="480" height="250" viewBox="0 0 480 250" xmlns="http://www.w3.org/2000/svg" font-family="Roboto, sans-serif">
  <rect x="0" y="0" width="480" height="250" rx="12" fill="#14161b" stroke="#33364b"/>
  <text x="16" y="30" font-size="16" font-weight="bold" fill="#e8ebef">LayoutGroup</text>
  <rect x="16" y="60" width="180" height="60" rx="8" fill="#1a1c22" stroke="#33364b"/>
  <text x="26" y="86" font-size="12" font-weight="bold" fill="#e8ebef">HBox</text>
  <text x="26" y="104" font-size="11" fill="#99a0ab">fila horizontal</text>
  <rect x="206" y="60" width="180" height="60" rx="8" fill="#1a1c22" stroke="#33364b"/>
  <text x="216" y="86" font-size="12" font-weight="bold" fill="#e8ebef">VBox</text>
  <text x="216" y="104" font-size="11" fill="#99a0ab">columna vertical</text>
  <rect x="16" y="140" width="180" height="60" rx="8" fill="#1a1c22" stroke="#33364b"/>
  <text x="26" y="166" font-size="12" font-weight="bold" fill="#e8ebef">Grid</text>
  <text x="26" y="184" font-size="11" fill="#99a0ab">celdas</text>
  <rect x="206" y="140" width="180" height="60" rx="8" fill="#1a1c22" stroke="#33364b"/>
  <text x="216" y="166" font-size="12" font-weight="bold" fill="#e8ebef">Margin</text>
  <text x="216" y="184" font-size="11" fill="#99a0ab">padding interno</text>
</svg>

## Tema

- Tema editable tipo `.ktheme`.
- Tema por canvas con fallback al tema integrado.
- Fuente por defecto Roboto Medium.

## Véase también

- [Interfaz del editor](editor.md)
- [Qué es KitsuEngine](kitsu.md)
