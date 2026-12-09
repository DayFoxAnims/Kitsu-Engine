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

  const HL_SPECS = {
    lua: { comment: "--[^\\n]*", string: "'[^']*'|\"[^\"]*\"|`[^`]*`" },
    cpp: { comment: "//[^\\n]*|/\\*[\\s\\S]*?\\*/", string: "\"(?:[^\"\\\\]|\\\\.)*\"|'(?:[^'\\\\]|\\\\.)*'" },
    json: { comment: "", string: "\"[^\"]*\"" },
    bash: { comment: "#[^\\n]*", string: "'[^']*'|\"[^\"]*\"" },
    ini: { comment: "#[^\\n]*", string: "\"[^\"]*\"|'[^']*'" },
    text: { comment: "", string: "" },
  };

  const HL_KEYWORDS = {
    lua: ["local", "function", "end", "if", "then", "else", "elseif", "while", "do", "repeat", "until", "return", "break", "true", "false", "nil", "and", "or", "not", "in"],
    cpp: ["class", "struct", "public", "private", "protected", "virtual", "const", "inline", "static", "constexpr", "return", "if", "else", "while", "for", "do", "switch", "case", "break", "continue", "new", "delete", "this", "using", "namespace", "typedef", "enum", "friend", "template", "typename", "true", "false", "nullptr"],
    json: ["true", "false", "null"],
    bash: ["if", "then", "else", "elif", "fi", "for", "in", "do", "done", "case", "esac", "function", "local", "export", "return", "while", "until", "break"],
    ini: [],
    text: [],
  };

  function highlight(code, lang) {
    const spec = HL_SPECS[lang] || HL_SPECS.text;
    const src = String(code == null ? "" : code);
    const commentSrc = spec.comment ? "(" + spec.comment + ")" : "(?!x)x";
    const stringSrc = spec.string ? "(" + spec.string + ")" : "(?!x)x";
    const wordSrc = "(\\b[A-Za-z_][A-Za-z0-9_]*\\b)";
    const numSrc = "(\\d[\\d_]*(?:\\.\\d+)?)";
    const re = new RegExp("(?<c>" + commentSrc + ")|(?<s>" + stringSrc + ")|(?<w>" + wordSrc + ")|(?<n>" + numSrc + ")", "gi");
    const kw = HL_KEYWORDS[lang] || [];
    const lowerKw = {};
    for (const k of kw) lowerKw[k.toLowerCase()] = true;
    const out = [];
    let last = 0;
    let m;
    re.lastIndex = 0;
    while ((m = re.exec(src)) !== null) {
      if (m.index > last) out.push(escapeHtml(src.slice(last, m.index)));
      const groups = m.groups || {};
      let cls = null;
      if (groups.c) cls = "c";
      else if (groups.s) cls = "s";
      else if (groups.w) { if (lowerKw[String(groups.w).toLowerCase()]) cls = "k"; }
      else if (groups.n) cls = "n";
      const text = m[0];
      out.push(cls ? '<span class="tok-' + cls + '">' + escapeHtml(text) + "</span>" : escapeHtml(text));
      last = m.index + text.length;
      if (text.length === 0) re.lastIndex += 1;
    }
    if (last < src.length) out.push(escapeHtml(src.slice(last)));
    return out.join("");
  }

  GLOBAL.KITSU_HIGHLIGHT = { highlight: highlight };
})();
