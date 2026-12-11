// SPDX-License-Identifier: MIT
// The Devices page (site/devices.html, published as devices.html): the four devices (in-page tabs), the jank moaudius's build. Its tab in the site's header, the
// work-in-progress warning at the top, no noindex, the two ways to have the board made (two in-page tabs), every picture
// shown exists and every picture in site/img/moaudius/ is shown, alt texts, the download links name files that exist on
// main, the hand-solder table equals fab/default/hand.csv, and the photos still to come are listed.
'use strict';
const assert = require('assert');
const fs = require('fs');
const path = require('path');
const { execFileSync } = require('child_process');
const load = require('./load_html.js');
const root = path.join(__dirname, '..');
let n = 0;
const ok = (c, m) => { assert.ok(c, m); n++; };
const html = fs.readFileSync(path.join(root, 'site', 'devices.html'), 'utf8');
ok(html === load(path.join(root, 'site', 'src', 'devices.html')), 'site/devices.html is the expansion of site/src/devices.html: run make page');
ok(html.includes('<title>Jank · Devices</title>'), 'title');
ok(!/name="robots"/.test(html) && !/noindex/.test(html), 'no noindex: the page is in the menu');

// the site's header: the shared w0ts site builder fills <!--w0ts:header--> (site.json's "nav": Devices after Manager; test_site.js)
ok(html.split('<!--w0ts:header-->').length === 2, 'the w0ts header mark, once');

// the warning: the first thing after the header
const main = html.slice(html.indexOf('<!--w0ts:header-->', html.indexOf('<body>')) + '<!--w0ts:header-->'.length);
const first = main.match(/<(\w+)([^>]*)>([\s\S]*?)<\/\1>/);
ok(/class="[^"]*\bwip\b/.test(first[2]) && /role="alert"/.test(first[2]), 'the work-in-progress box comes first, role alert');
// the first boards arrived (2026-12-11): the warning says what does not work yet, and points at the state section
ok(/work in progress/i.test(first[3]) && /arrived/i.test(first[3]) && /not finished/i.test(first[3]) && /cannot host/i.test(first[3]) && /own risk/i.test(first[3]), 'the warning says: work in progress, arrived but not finished, what does not work yet, own risk');
ok(html.includes('id="state"') && /USB host through a hub:<\/b> MIDI works, audio not confirmed yet/.test(html) && /DEVICE socket:<\/b> does not work/.test(html), 'the jank001 panel has the state of the first boards: host through a hub: MIDI works, audio not confirmed; the DEVICE socket does not');

// pictures
const IMG = path.join(root, 'site', 'img', 'moaudius');
const imgs = [...html.matchAll(/<img\b([^>]*)>/g)].map(m => m[1]);
const shown = new Set();
for (const a of imgs) {
  const src = (a.match(/\bsrc="([^"]+)"/) || [])[1];
  const alt = (a.match(/\balt="([^"]*)"/) || [])[1];
  ok(src && alt && alt.length > 15, `img ${src}: an alt text`);
  if (!src.startsWith('img/moaudius/')) continue;
  ok(fs.existsSync(path.join(root, 'site', src)), `${src} exists`);
  ok(/\bwidth="\d+"/.test(a) && /\bheight="\d+"/.test(a) && /loading="lazy"/.test(a), `${src}: width, height, lazy`);
  if (/\/jlc-/.test(src)) ok(/class="shot"/.test(a), `${src}: framed as a screenshot`);
  shown.add(path.basename(src));
}
for (const f of fs.readdirSync(IMG)) ok(shown.has(f), `site/img/moaudius/${f} is shown on the page`);

// download links: raw / blob / tree on main name paths that exist in the repo
const GH = 'https://github.com/w0ts/jank/';
const links = [...html.matchAll(/href="(https:\/\/github\.com\/w0ts\/jank\/(?:raw|blob|tree)\/main\/[^"#]*)"/g)].map(m => m[1]);
ok(links.length > 20, `links to the repo's files (${links.length})`);
for (const l of links) {
  const rel = decodeURIComponent(l.slice(GH.length).replace(/^(raw|blob|tree)\/main\//, ''));
  ok(fs.existsSync(path.join(root, rel)), `${l} names a file on main`);
}
const raw = new Set(links.filter(l => l.includes('/raw/main/')).map(l => l.slice((GH + 'raw/main/').length)));
for (const f of ['fab/full/gerbers.zip', 'fab/full/bom.csv', 'fab/full/cpl.csv', 'fab/default/gerbers.zip', 'fab/default/bom.csv',
  'fab/default/cpl.csv', 'fab/default/hand.csv', 'fab/default/lcsc-order.txt', 'strip/fab/bare/gerbers.zip',
  'strip/fab/assembled/gerbers.zip', 'strip/fab/assembled/bom.csv', 'strip/fab/assembled/cpl.csv',
  'case/box2-top-0.2.3mf', 'case/box2-bottom-cap-0.4.3mf']) ok(raw.has('hardware/jank-moaudius/' + f), `a download link to ${f}`);
// the case is box2 (top and bottom parts, screwed from below): its source is linked, the old box's files are not
ok(html.includes('hardware/jank-moaudius/case/box2.scad'), 'the case section links box2.scad');
ok(!/box-shell|box-lid|box\.scad/.test(html), 'no file of the old box (box.scad: shell and lid) is named');
ok(html.includes('href="https://www.waveshare.com/esp32-s3-lcd-2.htm"'), "the LCD-2 links Waveshare's own page");

// the four devices: the first in-page tab list, moaudius first and open, each tab with its panel
const devlist = html.match(/<div[^>]*role="tablist"[^>]*aria-label="Which device"[^>]*>([\s\S]*?)<\/div>/);
ok(devlist && html.indexOf(devlist[0]) < html.indexOf('aria-label="How the board is made"'), 'the device tab list comes first');
const devs = [...devlist[1].matchAll(/<button[^>]*role="tab"[^>]*aria-controls="([^"]+)"[^>]*>([\s\S]*?)<\/button>/g)].map(m => ({ id: m[1], text: m[2], sel: /aria-selected="true"/.test(m[0]) }));
ok(devs.map(d => d.text).join('|') === 'jank001|usbusb (mini)|usb (nano)|dac (cue)', 'the four device tabs, in order');
ok(devs.map(d => d.sel).join() === 'true,false,false,false', 'moaudius starts selected');
const devPanel = id => { const i = html.indexOf(`<div id="${id}" role="tabpanel"`); ok(i > 0, `device panel ${id}`); return html.slice(i, html.indexOf(`<!-- /${id} -->`, i)); };
const [pMo, pUU, pU, pD] = devs.map(d => devPanel(d.id));
ok(!/<div id="dev-moaudius"[^>]*hidden/.test(html) && /<div id="dev-usbusb"[^>]*hidden/.test(html) && /<div id="dev-usb"[^>]*hidden/.test(html)
  && /<div id="dev-dac"[^>]*hidden/.test(html), 'only the moaudius panel shows at first');
ok(pMo.includes('id="order"') && pMo.includes('id="together"') && pMo.includes('id="firmware"'), 'the moaudius build is in its panel');
for (const id of ['1005006987905528', '1005006955083287', '1005009174100984']) ok(pUU.includes(`https://www.aliexpress.com/item/${id}.html`), `usbusb: part ${id} linked`);
ok(/TYPE C PD 60W/.test(pUU) && /C-Type-c/.test(pUU), 'usbusb: the colours to pick');
ok(pU.includes('https://www.aliexpress.com/item/1005006987905528.html') && !pU.includes('1005006955083287'), 'usb: the XIAO, no hub');
ok(pUU.includes('install.html?flavour=jank-dn2-launchpadx'), 'usbusb: the Wishes controller flavour of the installer');
// the jank dac (cue): the Wishes cue page, the DAC's own page, both STLs and the box's source, every picture of site/img/dac/ shown, the wiring drawing
ok(pD.includes('https://w0ts.github.io/dn2-wishes/cue.html'), 'dac: links the Wishes cue page');
ok(pD.includes('https://www.adafruit.com/product/6309'), "dac: the DAC links Adafruit's page");
for (const f of ['stl/dac_case_base.stl', 'stl/dac_case_lid.stl']) ok(raw.has('hardware/dac-case/' + f), `dac: a download link to ${f}`);
ok(pD.includes('hardware/dac-case/dac_case.scad'), 'dac: the box section links dac_case.scad');
for (const f of fs.readdirSync(path.join(root, 'site', 'img', 'dac'))) ok(pD.includes(`src="img/dac/${f}"`), `dac: site/img/dac/${f} is shown`);
ok(pD.includes('id="dac-top"') && pD.includes('id="dac-t3"') && pD.includes('id="dac-t1"'), 'dac: the wiring drawing and its two pin tables');

// the moaudius's two ways: an in-page tab list with two tabs, each with its panel and its folder's files
const tablist = html.match(/<div[^>]*role="tablist"[^>]*aria-label="How the board is made"[^>]*>([\s\S]*?)<\/div>/);
ok(tablist && pMo.includes(tablist[0]), 'an in-page tab list, inside the moaudius panel');
const ways = [...tablist[1].matchAll(/<button[^>]*role="tab"[^>]*aria-controls="([^"]+)"[^>]*>([\s\S]*?)<\/button>/g)].map(m => ({ id: m[1], text: m[2] }));
ok(ways.map(w => w.text).join('|') === 'Fully assembled by JLCPCB|USB-C + through-hole by hand', 'the two tabs, in order');
const panel = id => { const i = html.indexOf(`id="${id}"`); ok(i > 0 && /role="tabpanel"/.test(html.slice(html.lastIndexOf('<', i), i + 200)), `panel ${id}`); return html.slice(i, html.indexOf('<!-- /panel -->', i)); };
const [full, hand] = ways.map(w => panel(w.id));
ok(full.includes('fab/full/gerbers.zip') && !full.includes('fab/default/'), 'the full panel uses fab/full/ only');
ok(hand.includes('fab/default/gerbers.zip') && hand.includes('fab/default/hand.csv') && hand.includes('lcsc-order.txt') && !hand.includes('fab/full/'), 'the hand panel uses fab/default/, hand.csv and lcsc-order.txt');
ok(/Standard/.test(full) && /Both Sides/.test(full) && full.includes('jlc-assembly-full.webp'), 'full: Standard, both sides');
ok(/Economic/.test(hand) && /Top Side/.test(hand) && hand.includes('jlc-assembly-default.webp'), 'hand: Economic, top side');

// the hand-solder table equals fab/default/hand.csv (its part lines)
const split = line => {   // one CSV line: fields, quotes removed
  const out = []; let cur = '', q = false;
  for (const ch of line) {
    if (ch === '"') q = !q; else if (ch === ',' && !q) { out.push(cur); cur = ''; } else cur += ch;
  }
  return [...out, cur];
};
const csv = fs.readFileSync(path.join(root, 'hardware/jank-moaudius/fab/default/hand.csv'), 'utf8').trim().split(/\r?\n/).slice(1).map(split);
const parts = csv.filter(r => r[3]).map(r => [r[0], r[3], r[4]].join(' '));
const table = hand.match(/<table class="hand">([\s\S]*?)<\/table>/);
ok(table, 'the hand panel has the hand-solder table');
const rows = [...table[1].matchAll(/<tr><td>([^<]*)<\/td><td>[^<]*<\/td><td>([^<]*)<\/td><td>([^<]*)<\/td><\/tr>/g)].map(m => [m[1], m[2], m[3]].join(' '));
ok(rows.join('|') === parts.join('|'), `the table lists hand.csv's parts: ${rows.length} rows`);

// tabs work by script: the second panel starts hidden, the first selected
ok(/aria-selected="true"[^>]*aria-controls="way-full"/.test(tablist[1]) || /aria-controls="way-full"[^>]*aria-selected="true"/.test(tablist[1]), 'the full tab starts selected');
ok(new RegExp(`id="${ways[1].id}"[^>]*hidden`).test(html), 'the hand panel starts hidden');

// photos still to come: marked boxes, listed by scripts/photo_todo.py (make page prints them)
const todo = [...html.matchAll(/class="msg PHOTO-TODO"[^>]*>Photo to come: ([^<]*)</g)].map(m => m[1]);
ok(todo.length >= 8, `photos to come: ${todo.length}`);
const listed = execFileSync('python3', [path.join(root, 'scripts', 'photo_todo.py'), path.join(root, 'site', 'devices.html')], { encoding: 'utf8' }).trim().split('\n').slice(1).map(l => l.replace(/^\s*-\s*/, ''));
ok(listed.join('|') === todo.join('|'), 'scripts/photo_todo.py lists the same photos');

// published
const script = fs.readFileSync(path.join(root, 'scripts', 'site_tree.py'), 'utf8');
ok(script.includes('"devices.html": "site/devices.html"'), 'site_tree.py puts site/devices.html at devices.html');
console.log(`devices page: ${n} checks passed (${todo.length} photos to come)`);
