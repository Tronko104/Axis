// Renders the mobile UI raster icons from the SVG definitions that live in
// docs/ui/axis-mobile-prototype.html, so the shipped art is the prototype's art and
// there is one source of truth. The prototype is the design reference; the runtime
// never reads it.
//
// Needs @resvg/resvg-js (SVG -> PNG) and Python 3 with Pillow (density resampling):
//   node tests/render_prototype_icons.mjs [repoRoot]
//
// Writes resources/icons/<name>.png (64), -hd (128) and -uhd (256), white on
// transparent (the shell tints every icon with setColor). The 256 px render is the
// only one resvg produces; 128 and 64 are area-filtered from it so the three densities
// share one geometry. Rendering each size separately moves thin strokes by a fraction
// of a pixel, which the asset audit sees as a different shape.
//
// The brand mark used by the rail logo and the floating button is rendered from the
// same "A" path the prototype draws inside `.axis-fab` and `.rail-logo`.

import fs from 'node:fs';
import path from 'node:path';
import { execFileSync } from 'node:child_process';
import { Resvg } from '@resvg/resvg-js';

const root = process.argv[2] || process.cwd();
const htmlPath = path.join(root, 'docs/ui/axis-mobile-prototype.html');
const outDir = path.join(root, 'resources/icons');
const html = fs.readFileSync(htmlPath, 'utf8');

function readIcon(name) {
    const re = new RegExp(`\\n\\s*${name}:\\s*'([^']+)'`);
    const m = html.match(re);
    return m ? m[1] : null;
}

// Prototype icon key -> shipped asset family.
const mapping = {
    home: 'axis_ic_home',
    gameplay: 'axis_ic_target',
    speedhack: 'axis_ic_gauge',
    bot: 'axis_ic_bot',
    cosmetic: 'axis_ic_sparkles',
    creator: 'axis_ic_wrench',
    bypass: 'axis_ic_shield_check',
    interface: 'axis_ic_sliders_horizontal',
    input: 'axis_ic_input_buffer',
    touch: 'axis_ic_gamepad_2',
    shield: 'axis_ic_shield',
    eye: 'axis_ic_eye',
    monitor: 'axis_ic_monitor',
    cpu: 'axis_ic_cpu',
    list: 'axis_ic_list',
    gear: 'axis_ic_settings',
    play: 'axis_ic_play',
    pause: 'axis_ic_pause',
    stop: 'axis_ic_stop',
    restart: 'axis_ic_restart',
    trash: 'axis_ic_trash_2',
    plus: 'axis_ic_plus',
    check: 'axis_ic_check',
    step: 'axis_ic_step',
};

// Top-bar glyphs are inline in their buttons rather than in the ICONS map.
function inlineSvg(needle) {
    const idx = html.indexOf(needle);
    if (idx < 0) return null;
    const start = html.lastIndexOf('<svg', idx);
    const end = html.indexOf('</svg>', idx);
    if (start < 0 || end < 0) return null;
    return html.slice(start, end + 6);
}

const extras = {
    axis_ic_search: inlineSvg('circle cx="11" cy="11" r="8"'),
    axis_ic_sun: inlineSvg('M12 2v2M12 20v2'),
    axis_ic_user: inlineSvg('M20 21v-2a4 4 0 0 0-4-4H8'),
    axis_ic_x: inlineSvg('M18 6L6 18M6 6l12 12'),
};

// The brand mark: the same two paths in `.axis-fab` and `.rail-logo`.
const brand = `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="#ffffff" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round">
  <path d="M12 2L3 21h6l1.5-4h3L15 21h6L12 2z" stroke-linejoin="round"/>
  <path d="M10.5 13h3" stroke-linecap="round"/>
</svg>`;

function normalise(svg) {
    // Every source svg is a 24-unit Lucide-style outline. Force the box, drop the
    // per-use width/height, and make the stroke/fill explicit white so the PNG is a
    // mask the shell can tint.
    let s = svg.replace(/stroke="currentColor"/g, 'stroke="#ffffff"')
               .replace(/stroke="var\(--accent\)"/g, 'stroke="#ffffff"')
               .replace(/fill="currentColor"/g, 'fill="#ffffff"')
               .replace(/<svg\b([^>]*)>/, (m, attrs) => {
                   const a = attrs
                       .replace(/\s(width|height)="[^"]*"/g, '')
                       .replace(/\sviewBox="[^"]*"/g, '');
                   return `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"${a}>`;
               });
    // Some inline buttons rely on the CSS `color` rather than a stroke attribute.
    if (!/<svg\b[^>]*\sstroke=/.test(s)) {
        s = s.replace(/<svg\b/, '<svg stroke="#ffffff"');
    }
    return s;
}

function render(svg, size) {
    const resvg = new Resvg(svg, {
        fitTo: { mode: 'width', value: size },
        background: 'rgba(0,0,0,0)',
        shapeRendering: 1, // geometricPrecision
        textRendering: 1,
    });
    return resvg.render().asPng();
}

const written = [];
function emit(asset, svg) {
    fs.writeFileSync(path.join(outDir, `${asset}-uhd.png`), render(svg, 256));
    written.push(asset);
}

for (const [key, asset] of Object.entries(mapping)) {
    const raw = readIcon(key);
    if (!raw) {
        console.error(`missing prototype icon: ${key}`);
        continue;
    }
    emit(asset, normalise(raw));
}

for (const [asset, raw] of Object.entries(extras)) {
    if (!raw) {
        console.error(`missing inline svg for ${asset}`);
        continue;
    }
    emit(asset, normalise(raw));
}

emit('axis_ic_logo', brand);

const resample = `
import sys, os
from PIL import Image
out, names = sys.argv[1], sys.argv[2].split(',')
for name in names:
    im = Image.open(os.path.join(out, name + '-uhd.png')).convert('RGBA')
    alpha = im.getchannel('A')
    # Keep RGB pure white so the tinted sprite never picks up a dark fringe from the
    # transparent texels; only the alpha channel carries the shape.
    white = Image.new('L', im.size, 255)
    im = Image.merge('RGBA', (white, white, white, alpha))
    for suffix, size in (('-hd', 128), ('', 64)):
        im.resize((size, size), Image.LANCZOS).save(os.path.join(out, name + suffix + '.png'))
`;
execFileSync('python3', ['-c', resample, outDir, written.join(',')], { stdio: 'inherit' });

console.log(`rendered ${written.length} icons x 3 densities from the prototype svgs`);
