// Minimal static host for the Axis build artifact: "/" shows a one-link page,
// everything else is served straight from the uploaded assets.
const PAGE = `<!doctype html>
<html lang="it"><meta charset="utf-8"><title>Axis build d15e643</title>
<style>body{background:#0b0b0f;color:#e8e8ed;font:15px/1.6 system-ui,sans-serif;display:grid;place-items:center;height:100vh;margin:0}
main{max-width:34rem;padding:2rem;border:1px solid #24242c;border-radius:14px;background:#111116}
a{color:#00e5ff}h1{font-size:1.15rem;margin:0 0 .5rem}code{background:#1a1a22;padding:.1rem .35rem;border-radius:5px;font-size:.85em}
p{margin:.4rem 0}small{color:#8a8a99}</style>
<main><h1>Axis &mdash; build <code>1e732e3</code></h1>
<p>Run #236 &middot; Android64 / Android32 / Windows</p>
<p><a href="/axis.geode">Scarica axis.geode</a> (3.968.148 byte)</p>
<p><small>sha256 57a9887e3179a9a63034d895805518dae7872342227e0945bf2a62c117b825b6</small></p>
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
