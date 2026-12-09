(function () {
  "use strict";

  const GLOBAL = (typeof window !== "undefined") ? window : globalThis;
  const DOCS = GLOBAL.KITSU_DOCS || {};
  const NAV = GLOBAL.KITSU_NAV || [];
  const MARKDOWN = GLOBAL.KITSU_MARKDOWN;
  const HIGHLIGHT = GLOBAL.KITSU_HIGHLIGHT;
  const SEARCH = GLOBAL.KITSU_SEARCH;

  const state = { key: null, page: null, headings: [] };

  function keyFromHash() {
    let h = location.hash || "#/";
    if (h.length > 1 && h[0] === "#") h = h.slice(1);
    if (h.charAt(0) === "/") h = h.slice(1);
    return h;
  }

  function defaultKey() {
    for (const s of NAV) {
      for (const it of s.items || []) {
        if (it && it.key) return it.key;
      }
    }
    return null;
  }

  function esc(s) {
    return String(s == null ? "" : s).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
  }

  function routeTo(key) {
    const next = "#/" + key;
    if (location.hash === next) setPage(key);
    else location.hash = next;
  }

  function renderSidebar() {
    const nav = document.getElementById("sidebar");
    if (!nav) return;
    nav.innerHTML = "";
    for (const s of NAV) {
      const sec = document.createElement("div");
      sec.className = "sidebar-section";
      const heading = document.createElement("h2");
      heading.className = "sidebar-heading";
      heading.textContent = s.section;
      sec.appendChild(heading);
      const links = document.createElement("div");
      links.className = "sidebar-links";
      for (const it of s.items || []) {
        const a = document.createElement("a");
        a.href = "#/" + it.key;
        a.setAttribute("data-key", it.key);
        a.className = "sidebar-link" + (it.sub ? " sub" : "");
        a.textContent = it.title;
        links.appendChild(a);
      }
      sec.appendChild(links);
      nav.appendChild(sec);
    }
    nav.querySelectorAll("a").forEach(function (a) {
      const k = a.getAttribute("data-key");
      a.classList.toggle("active", k === state.key);
    });
  }

  function renderToc() {
    const toc = document.getElementById("toc");
    if (!toc) return;
    toc.innerHTML = "";
    const hs = (state.headings || []).filter(function (h) { return h.tag === "h2" || h.tag === "h3"; });
    if (!hs.length) return;
    const wrap = document.createElement("div");
    wrap.className = "toc";
    const title = document.createElement("h2");
    title.textContent = "En esta página";
    const ul = document.createElement("ul");
    for (const h of hs) {
      const li = document.createElement("li");
      const a = document.createElement("a");
      a.href = "#/" + state.key;
      if (h.id) a.setAttribute("data-toc-id", h.id);
      a.className = h.tag === "h3" ? "toc-h3" : "";
      a.textContent = h.text;
      a.addEventListener("click", function (ev) {
        ev.preventDefault();
        const el = document.getElementById(h.id);
        if (el) el.scrollIntoView({ behavior: "smooth", block: "start" });
      });
      li.appendChild(a);
      ul.appendChild(li);
    }
    wrap.appendChild(title);
    wrap.appendChild(ul);
    toc.appendChild(wrap);
  }

  function highlightCodeBlocks(container) {
    if (!HIGHLIGHT) return;
    const codes = container.querySelectorAll("pre code");
    for (const code of Array.from(codes)) {
      const lang = String(code.className || "").replace(/^lang-/, "") || "text";
      code.innerHTML = HIGHLIGHT.highlight(code.textContent || "", lang);
    }
  }

  function setupCopyButtons(container) {
    const pres = container.querySelectorAll("pre");
    pres.forEach(function (pre) {
      if (pre.getAttribute("data-copy") === "1") return;
      pre.setAttribute("data-copy", "1");
      const code = pre.querySelector("code");
      const text = code ? (code.textContent || "") : (pre.textContent || "");
      const btn = document.createElement("button");
      btn.type = "button";
      btn.className = "copy-btn";
      btn.textContent = "Copiar";
      btn.addEventListener("click", function () {
        const done = function () { btn.textContent = "Copiado"; };
        const fail = function () { btn.textContent = "Copiar"; };
        if (navigator.clipboard && navigator.clipboard.writeText) navigator.clipboard.writeText(text).then(done).catch(fail);
        else fail();
      });
      pre.appendChild(btn);
    });
  }

  function setPage(key) {
    const content = document.getElementById("content");
    const h1 = document.getElementById("page-title");
    const sub = document.getElementById("page-subtitle");
    if (!content) return;
    const page = DOCS[key] || null;
    state.key = key;
    state.page = page;
    renderSidebar();
    if (!page) {
      content.innerHTML = '<h1>Página no encontrada</h1><p>La ruta <code>' + esc(key) + "</code> no existe en la documentación.</p>";
      if (h1) h1.textContent = "Página no encontrada";
      if (sub) sub.textContent = "";
      state.headings = [];
      renderToc();
      return;
    }
    if (h1) h1.textContent = page.title || key;
    if (sub) sub.textContent = page.section ? "Sección: " + page.section : "";
    content.innerHTML = MARKDOWN.render(page.markdown) || "";
    const headings = [];
    content.querySelectorAll("h2[id], h3[id]").forEach(function (el) {
      headings.push({ tag: el.tagName.toLowerCase(), id: el.id, text: el.textContent });
    });
    state.headings = headings;
    renderToc();
    highlightCodeBlocks(content);
    setupCopyButtons(content);
    document.title = (page.title || "KitsuEngine Docs") + " — KitsuEngine Docs";
  }

  function allDocsEntries() {
    const out = [];
    for (const k of Object.keys(DOCS)) {
      const p = DOCS[k];
      out.push({ key: k, title: p.title || k, section: p.section || "", text: p.markdown || "" });
    }
    return out;
  }

  let searchTimer = null;
  function onSearchInput(value) {
    const q = String(value || "").trim();
    const box = document.getElementById("search-results");
    const input = document.getElementById("search-input");
    if (!box || !input) return;
    if (q.length < 2) { box.hidden = true; box.innerHTML = ""; return; }
    const entries = allDocsEntries();
    const results = SEARCH.search(q, entries, 8);
    if (!results.length) {
      box.innerHTML = '<a href="#/404"><span class="sr-title">Sin resultados</span></a>';
      box.hidden = false;
      return;
    }
    box.innerHTML = "";
    for (const r of results) {
      const a = document.createElement("a");
      a.href = "#/" + r.key;
      a.setAttribute("data-key", r.key);
      const t = document.createElement("span");
      t.className = "sr-title";
      t.textContent = r.title;
      const d = document.createElement("span");
      d.className = "sr-text";
      d.textContent = r.section;
      a.appendChild(t);
      a.appendChild(d);
      box.appendChild(a);
    }
    box.hidden = false;
  }

  function closeSidebar() {
    document.body.classList.remove("nav-open");
    const sb = document.getElementById("sidebar");
    if (sb) sb.classList.remove("open");
  }

  function init() {
    renderSidebar();
    renderToc();
    const key = keyFromHash() || defaultKey();
    setPage(key);

    window.addEventListener("hashchange", function () { setPage(keyFromHash()); });

    document.addEventListener("click", function (ev) {
      const t = ev.target;
      const el = t && t.closest ? t.closest("a[data-key]") : null;
      if (el) {
        ev.preventDefault();
        routeTo(el.getAttribute("data-key"));
        if (window.innerWidth < 921) closeSidebar();
      }
    });

    const menuBtn = document.getElementById("topbar-menu");
    const backdrop = document.getElementById("sidebar-backdrop");
    if (menuBtn) {
      menuBtn.addEventListener("click", function (ev) {
        ev.preventDefault();
        ev.stopPropagation();
        const open = document.body.classList.toggle("nav-open");
        menuBtn.setAttribute("aria-expanded", open ? "true" : "false");
        if (backdrop) backdrop.hidden = !open;
      });
    }
    if (backdrop) backdrop.addEventListener("click", function () { closeSidebar(); });

    const input = document.getElementById("search-input");
    const box = document.getElementById("search-results");
    if (input) {
      input.addEventListener("input", function () {
        clearTimeout(searchTimer);
        const v = input.value;
        searchTimer = setTimeout(function () { onSearchInput(v); }, 160);
      });
      input.addEventListener("keydown", function (ev) {
        if (ev.key === "Escape") {
          input.value = "";
          clearTimeout(searchTimer);
          if (box) { box.hidden = true; box.innerHTML = ""; }
        }
      });
    }

    const tocEl = document.getElementById("toc");
    if (tocEl) {
      tocEl.addEventListener("click", function (ev) {
        const a = ev.target && ev.target.closest ? ev.target.closest("a") : null;
        if (!a) return;
        const id = a.getAttribute("data-toc-id");
        if (!id) return;
        ev.preventDefault();
        const el = document.getElementById(id);
        if (el) el.scrollIntoView({ behavior: "smooth", block: "start" });
      });
    }
  }

  if (document.readyState === "loading") {
    document.addEventListener("DOMContentLoaded", init);
  } else {
    init();
  }
})();
