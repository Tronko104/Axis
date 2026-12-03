// Reproduce the measurements in tests/layout_reference.json.
//
// The committed numbers were produced by exactly these getBoundingClientRect
// expressions, executed in Chromium through the Freebuff cloud browser
// (Playwright `page.evaluate`) against
//   http://127.0.0.1:3002/axis-mobile-prototype.html
// served from docs/ui with `python3 -m http.server 3002 --bind 0.0.0.0
// --directory docs/ui`, at viewport 900x520 with the Inter webfont loaded.
//
// To run it outside that environment:
//   npm i -D playwright && npx playwright install chromium
//   node tests/measure_prototype.mjs
//
// It prints the same JSON shape the fixture stores under "raw" plus the flattened
// "values" the CI compares against src/UI/MobileShellModel.hpp.

import { chromium } from 'playwright';
import { fileURLToPath, pathToFileURL } from 'node:url';
import path from 'node:path';

const here = path.dirname(fileURLToPath(import.meta.url));
const page_url = pathToFileURL(path.resolve(here, '../docs/ui/axis-mobile-prototype.html')).href;

const browser = await chromium.launch();
const page = await browser.newPage({ viewport: { width: 900, height: 520 } });
await page.goto(page_url, { waitUntil: 'load' });
await page.waitForTimeout(600);

const out = await page.evaluate(async () => {
  const rect = (el) => {
    if (!el) return null;
    const b = el.getBoundingClientRect();
    return { x: +b.x.toFixed(2), y: +b.y.toFixed(2), w: +b.width.toFixed(2), h: +b.height.toFixed(2) };
  };
  const stage = document.querySelector('#phoneStage').getBoundingClientRect();
  const rel = (o) => (o ? { x: +(o.x - stage.x).toFixed(2), y: +(o.y - stage.y).toFixed(2), w: o.w, h: o.h } : null);
  const wait = (ms) => new Promise((r) => setTimeout(r, ms));

  // The sheet only exists once the rail badge is clicked.
  document.querySelector('.rail-status').click();
  await wait(450);

  const sheet = document.querySelector('#statusSheet');
  const head = sheet.querySelector('.sheet-head');
  const close = head.querySelector('.icon-btn');
  const body = sheet.querySelector('.sheet-body');
  const rows = [...sheet.querySelectorAll('.active-row')];
  const sw = rows[0] ? rows[0].querySelector('.switch') : null;
  const disable = sheet.querySelector('.btn.danger');
  const tele = document.querySelector('.telemetry-bar');
  const items = [...tele.children].map((e) => ({ text: e.textContent.trim().slice(0, 24), ...rel(rect(e)) }));

  return {
    stage: { w: stage.width, h: stage.height },
    fontsInter: document.fonts.check('12px Inter'),
    raw: {
      sheet: rel(rect(sheet)),
      head: rel(rect(head)),
      close: rel(rect(close)),
      body: rel(rect(body)),
      row: rel(rect(rows[0])),
      row2: rel(rect(rows[1])),
      rowGap: rows[1] ? +(rows[1].getBoundingClientRect().top - rows[0].getBoundingClientRect().bottom).toFixed(2) : null,
      switch: rel(rect(sw)),
      disableAll: rel(rect(disable)),
      badge: rel(rect(document.querySelector('.rail-status'))),
      railItem: rel(rect(document.querySelector('.rail-item'))),
      logo: rel(rect(document.querySelector('.rail-logo'))),
      telemetry: rel(rect(tele)),
      telemetryItems: items,
      chip: rel(rect(document.querySelector('.quick-chip'))),
      topIcon: rel(rect(document.querySelector('.topbar .icon-btn'))),
    },
  };
});

console.log(JSON.stringify(out, null, 2));
await browser.close();
