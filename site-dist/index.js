// Minimal static host for the Axis build artifact: "/" shows a one-link page,
// everything else is served straight from the uploaded assets.
const PAGE = `<!doctype html>
<html lang="it"><meta charset="utf-8"><title>Axis build 31e09ef</title>
<style>body{background:#0b0b0f;color:#e8e8ed;font:15px/1.6 system-ui,sans-serif;display:grid;place-items:center;height:100vh;margin:0}
main{max-width:34rem;padding:2rem;border:1px solid #24242c;border-radius:14px;background:#111116}
a{color:#00e5ff}h1{font-size:1.15rem;margin:0 0 .5rem}code{background:#1a1a22;padding:.1rem .35rem;border-radius:5px;font-size:.85em}
p{margin:.4rem 0}small{color:#8a8a99}</style>
<main><h1>Axis &mdash; build <code>31e09ef</code></h1>
<p>Run #245 &middot; Android64 / Android32 / Windows</p>
<p><a href="/axis.geode">Scarica axis.geode</a> (3.981.256 byte)</p>
<p><small>sha256 d2e41386761eac72eded74d67451c93754c31dc792dcbd797d397dd2f8612bcf</small></p>
</main></html>`;

export default {
  async fetch(request, env) {
    const url = new URL(request.url);
    if (url.pathname === "/" || url.pathname === "") {
      return new Response(PAGE, { headers: { "content-type": "text/html; charset=utf-8" } });
    }
    if (url.pathname === "/HACKS.txt") {
      const asset = await env.ASSETS.fetch(request);
      if (!asset.ok) return asset;
      const headers = new Headers(asset.headers);
      headers.set("content-type", "text/plain; charset=utf-8");
      headers.set("content-disposition", 'attachment; filename="HACKS.txt"');
      return new Response(asset.body, { status: 200, headers });
    }
    return env.ASSETS.fetch(request);
  },
};
