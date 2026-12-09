(function () {
  "use strict";

  const GLOBAL = (typeof window !== "undefined") ? window : globalThis;

  function buildIndex(entries) {
    const out = [];
    for (const e of entries || []) {
      out.push({
        key: e.key,
        title: e.title,
        section: e.section || "",
        text: e.text || "",
      });
    }
    return out;
  }

  function pageText(page) {
    const src = page ? page.markdown : "";
    return String(src)
      .replace(/```[\s\S]*?```/g, " ")
      .replace(/[#>*`\-_[\]()+!]/g, " ")
      .replace(/\s+/g, " ")
      .trim();
  }

  function search(query, index, limit) {
    const q = String(query || "").trim().toLowerCase();
    if (!q) return [];
    const results = [];
    for (const e of index) {
      const hayTitle = String(e.title || "").toLowerCase();
      const hayText = pageText({ markdown: e.text });
      let score = 0;
      if (hayTitle.indexOf(q) >= 0) score += 10;
      const body = hayText.indexOf(q);
      if (body >= 0) score += 5;
      if (score > 0) results.push({ key: e.key, title: e.title, section: e.section, score: score });
    }
    results.sort(function (a, b) { return b.score - a.score; });
    const lim = limit || 8;
    return results.slice(0, lim);
  }

  GLOBAL.KITSU_SEARCH = { buildIndex: buildIndex, search: search, pageText: pageText };
})();
