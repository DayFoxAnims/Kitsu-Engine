# Documentación de KitsuEngine

Documentación técnica y de usuario del motor, publicada como sitio web estático
con HTML5, CSS y Markdown.

## Contenido

- `content/`: fuentes Markdown (una o varias por sección).
- `content.js`: generado por el empaquetador; contiene `window.KITSU_DOCS` y
  `window.KITSU_NAV`.
- `site/`: (reservado para estilos/scripts estáticos si se separa del contenido).
- `assets/`: estilos, scripts, diagramas y fuentes del visor.
- `tools/build_docs.py`: empaquetador de Markdown -> `content.js`.

## Ver el sitio

Construir el contenido (necesario tras editar Markdown):

```bash
python3 docs/tools/build_docs.py
```

Abrir el visor:

- Doble clic en `docs/index.html` (contenido embebido vía `content.js`).
- Servidor local:

```bash
python3 -m http.server 8000
# abrir http://localhost:8000/docs/index.html
```

## Editar documentación

1. Editar archivos `.md` en `docs/content/`.
2. Ejecutar `python3 docs/tools/build_docs.py`.
3. Recargar el navegador.

## Estructura del visor

- `index.html`: shell HTML5.
- `assets/css/style.css`: tema Dark Fox, layout, responsive, print.
- `assets/js/markdown.js`: parser Markdown.
- `assets/js/highlight.js`: resaltado de código.
- `assets/js/search.js`: índice y búsqueda.
- `assets/js/app.js`: router, sidebar, TOC, búsqueda, copiar código.

## Decisiones de diseño

- Sin CDN ni librerías externas.
- Markdown canónico; render en cliente.
- Sin capturas de pantalla del editor; diagramas SVG en `assets/img/diagrams/`.
- Estética Dark Fox con acento naranja.
- Español (con código/identificadores en inglés).

## Véase también

- [Inicio](../content/inicio/kitsu.md)
- [Editor](../content/editor/editor.md)
