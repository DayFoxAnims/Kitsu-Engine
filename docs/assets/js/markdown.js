(function () {
  "use strict";

  const GLOBAL = (typeof window !== "undefined") ? window : globalThis;

  function escapeHtml(s) {
    s = String(s == null ? "" : s);
    return s
      .replace(/&/g, "&amp;")
      .replace(/</g, "&lt;")
      .replace(/>/g, "&gt;")
      .replace(/"/g, "&quot;")
      .replace(/'/g, "&#39;");
  }

  function slugify(s) {
    return String(s || "")
      .toLowerCase()
      .normalize("NFD")
      .replace(/[\u0300-\u036f]/g, "")
      .replace(/[^a-z0-9]+/g, "-")
      .replace(/^-+|-+$/g, "");
  }

  function renderInline(text) {
    let out = escapeHtml(text);
    out = out.replace(/!\[([^\]]*)\]\(([^)]+)\)/g, function (_m, alt, src) {
      return '<img src="' + src + '" alt="' + alt + '">';
    });
    out = out.replace(/`([^`]+)`/g, function (_m, code) { return "<code>" + code + "</code>"; });
    out = out.replace(/\*\*([^*]+)\*\*/g, function (_m, b) { return "<strong>" + b + "</strong>"; });
    out = out.replace(/\*([^*]+)\*/g, function (m, e) { return "<em>" + e + "</em>"; });
    out = out.replace(/\[([^\]]+)\]\(([^)]+)\)/g, function (_m, label, href) {
      const docsLocal = GLOBAL.KITSU_DOCS || {};
      const clean = String(href || "").split("#")[0].trim();
      const base = clean.replace(/\.md$/i, "");
      const parts = base.split("/").filter(Boolean);
      let target = null;
      if (parts.length && docsLocal[base]) target = base;
      else {
        for (const k of Object.keys(docsLocal)) {
          if (k === base || k.endsWith("/" + base)) { target = k; break; }
        }
      }
      const finalHref = target ? "#/" + target : String(href || "");
      return '<a href="' + finalHref + '">' + String(label) + "</a>";
    });
    return out;
  }

  function isTableLine(line) {
    return /^\s*\|.*\|\s*$/.test(line);
  }

  function tableRows(lines) {
    const rows = [];
    for (let i = 0; i < lines.length; ++i) {
      const t = lines[i].trim();
      if (!t.startsWith("|") || !t.endsWith("|")) break;
      const cells = t.slice(1, -1).split("|").map(function (c) { return c.trim(); });
      rows.push(cells);
      if (i + 1 < lines.length && /^\s*\|[\s:|-]*\|/.test(lines[i + 1])) i++;
    }
    return rows;
  }

  function renderTable(rows) {
    if (rows.length < 2) return "";
    const head = rows[0];
    const body = rows.slice(2);
    let html = '<table><thead><tr>';
    for (let c = 0; c < head.length; ++c) html += "<th>" + renderInline(head[c]) + "</th>";
    html += "</tr></thead><tbody>";
    for (const r of body) {
      html += "<tr>";
      for (let c = 0; c < r.length; ++c) html += "<td>" + renderInline(r[c]) + "</td>";
      html += "</tr>";
    }
    html += "</tbody></table>";
    return html;
  }

  function renderBlockquote(lines) {
    const inner = lines.map(function (l) { return l.replace(/^\s*>\s?/, ""); }).join("\n");
    return "<blockquote>" + renderMarkdown(inner) + "</blockquote>";
  }

  function renderMarkdown(src) {
    const lines = String(src == null ? "" : src).replace(/\r\n/g, "\n").split("\n");
    const blocks = [];
    const para = [];
    let inCode = false;
    let codeLang = "lua";
    let codeLines = [];

    function flushPara() {
      if (para.length) {
        const text = para.join(" ").trim();
        if (text) blocks.push({ type: "p", text: text });
        para.length = 0;
      }
    }
    function flushCode() {
      if (inCode) {
        const code = codeLines.join("\n");
        const highlighted = GLOBAL.KITSU_HIGHLIGHT
          ? GLOBAL.KITSU_HIGHLIGHT.highlight(code, codeLang)
          : escapeHtml(code);
        blocks.push({ type: "code", html: '<pre><code class="lang-' + codeLang + '">' + highlighted + "</code></pre>" });
      }
      inCode = false;
      codeLines = [];
    }

    let i = 0;
    while (i < lines.length) {
      const line = lines[i];

      const fence = /^```([A-Za-z0-9_-]*)\s*$/.exec(line);
      if (fence) {
        flushPara();
        if (!inCode) { inCode = true; codeLang = fence[1] || "lua"; codeLines = []; }
        ++i;
        while (i < lines.length && !/^```/.test(lines[i])) { codeLines.push(lines[i]); ++i; }
        if (i < lines.length && /^```/.test(lines[i])) { ++i; }
        flushCode();
        continue;
      }
      if (inCode) { codeLines.push(line); ++i; continue; }

      const h = /^(#{1,6})\s+(.*)$/.exec(line);
      if (h) {
        flushPara();
        const level = h[1].length;
        const text = h[2].trim();
        blocks.push({ type: "h", level: level, text: text, id: slugify(text) });
        ++i;
        continue;
      }

      if (isTableLine(line)) {
        flushPara();
        const rows = [];
        while (i < lines.length && isTableLine(lines[i])) {
          const part = tableRows([lines[i]]);
          for (const r of part) rows.push(r);
          ++i;
        }
        const htmlTable = renderTable(rows);
        if (htmlTable) blocks.push({ type: "html", text: htmlTable });
        continue;
      }

      const list = /^(\s*)([-*+]|\d+[.)])\s+(.*)$/.exec(line);
      if (list) {
        flushPara();
        const ordered = /\d/.test(list[2][0]);
        const items = [];
        while (i < lines.length) {
          const m = /^(\s*)([-*+]|\d+[.)])\s+(.*)$/.exec(lines[i]);
          if (!m) break;
          if ((/\d/.test(m[2][0])) !== ordered) break;
          items.push({ ordered: ordered, marker: m[2], text: m[3] });
          ++i;
        }
        const tag = ordered ? "ol" : "ul";
        const htmlList = "<" + tag + ">" + items.map(function (it, idx) {
          const inner = renderInline(it.text);
          const startAttr = it.ordered ? ' start="' + (parseInt((it.marker || "").replace(/[^\d]/g, ""), 10) || (idx + 1)) + '"' : "";
          return "<li" + startAttr + ">" + inner + "</li>";
        }).join("") + "</" + tag + ">";
        blocks.push({ type: "html", text: htmlList });
        continue;
      }

      if (/^\s*>/.test(line)) {
        flushPara();
        const q = [];
        while (i < lines.length && /^\s*>/.test(lines[i])) { q.push(lines[i].replace(/^\s*>\s?/, "")); ++i; }
        blocks.push({ type: "html", text: renderBlockquote(q) });
        continue;
      }

      if (/^\s*(-{3,}|\*{3,}|_{3,})\s*$/.test(line)) {
        flushPara();
        blocks.push({ type: "hr" });
        ++i;
        continue;
      }

      const t = line.trim();
      if (/^<[a-zA-Z]/.test(t)) {
        flushPara();
        const blockLines = [t];
        ++i;
        while (i < lines.length && /^<(\/)?[A-Za-z]/.test(lines[i].trim())) {
          blockLines.push(lines[i].trim());
          ++i;
        }
        blocks.push({ type: "html", text: blockLines.join("\n") });
        continue;
      }

      if (/^\s*$/.test(line)) { flushPara(); ++i; continue; }

      para.push(line);
      ++i;
    }
    flushPara();
    flushCode();

    const out = [];
    for (const b of blocks) {
      if (b.type === "h") out.push('<h' + b.level + ' id="' + b.id + '">' + renderInline(b.text) + '</h' + b.level + '>');
      else if (b.type === "p") out.push("<p>" + renderInline(b.text) + "</p>");
      else if (b.type === "code") out.push(b.html);
      else if (b.type === "html") out.push(b.text);
      else if (b.type === "hr") out.push("<hr>");
    }
    return out.join("\n");
  }

  GLOBAL.KITSU_MARKDOWN = { render: renderMarkdown, escapeHtml: escapeHtml, slugify: slugify };
})();
