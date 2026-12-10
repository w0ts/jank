// SPDX-License-Identifier: MIT
// The site's pages (site/index.html About, site/install.html Install, site/jank.html Manager, site/devices.html Devices): the same header on each, tabs in
// order, the open one marked, the built files equal their templates, every relative link and image resolves.
// About, Install and Build mark <!--w0ts:header-->: the shared w0ts site builder fills it from site.json's "nav" (the same
// tabs); the Device page keeps its own header (the firmware embeds the same file).
'use strict';
const assert = require('assert');
const fs = require('fs');
const path = require('path');
const load = require('./load_html.js');
const root = path.join(__dirname, '..');
const ok = (c, m) => { assert.ok(c, m); n++; };
let n = 0;
const PAGES = [['index.html', 'About', 'src/index.html'], ['install.html', 'Installer', 'src/install.html'], ['jank.html', 'Manager', 'src/jank.html'], ['devices.html', 'Devices', 'src/devices.html']];
const published = { 'index.html': 'index.html', 'install.html': 'install.html', 'manager.html': 'jank.html', 'devices.html': 'devices.html' };
const navOf = h => h.match(/<nav[^>]*aria-label="Jank pages"[^>]*>([\s\S]*?)<\/nav>/)[1];
const tabsOf = h => [...navOf(h).matchAll(/<a href="([^"]+)"([^>]*)>([\s\S]*?)<\/a>/g)].map(m => ({ href: m[1], cur: /aria-current="page"/.test(m[2]), text: m[3] }));
for (const [file, name, src] of PAGES) {
  const html = fs.readFileSync(path.join(root, 'site', file), 'utf8');
  ok(html === load(path.join(root, 'site', src)), `site/${file} is the expansion of site/${src}: run make page`);
  ok(html.includes(`<title>Jank · ${name}</title>`), `${file}: title`);
  if (file === 'jank.html') ok(/<div class="titlebar"><h1><a href="https:\/\/w0ts.github.io\/">w0ts<\/a> \/ Jank<\/h1><\/div>/.test(html), `${file}: title bar`);
  ok(/--accent: #9770c6/.test(html), `${file}: Jank's accent`);
  if (file !== 'jank.html') {
    ok(html.split('<!--w0ts:header-->').length === 2 && html.split('<!--w0ts:switcher-->').length === 2, `${file}: the w0ts header and switcher marks, once each`);
    continue;
  }
  const tabs = tabsOf(html);
  ok(tabs.map(t => t.href).join() === './,install.html,manager.html,devices.html,https://github.com/w0ts/jank', `${file}: tab links, GitHub last`);
  ok(tabs.filter(t => t.cur).map(t => t.text).join() === name, `${file}: only ${name} is the current tab`);
  ok(!/<a [^>]*href="[^"]*"[^>]*target=/.test(navOf(html)), `${file}: tabs open in the same tab`);
}
// what is published: every relative link and image of each page names a file the publish script puts there
for (const [pub, file] of Object.entries(published)) {
  const html = fs.readFileSync(path.join(root, 'site', file), 'utf8');
  for (const m of html.matchAll(/(?:href|src)="([^"#:]*)(?:#[^"]*)?"/g)) {
    const t = m[1];
    if (!t || t.startsWith('data') ) continue;
    const there = t === './' ? 'index.html' : t.split('?')[0];   // a page's own query (install.html?flavour=...) names the same file
    ok(Object.keys(published).includes(there) || fs.existsSync(path.join(root, 'site', there)), `${pub}: ${t} resolves`);
  }
}
// site.json lays them out (the shared w0ts site builder): the same names, and the tabs in the same order
const site = JSON.parse(fs.readFileSync(path.join(root, 'site.json'), 'utf8'));
const copies = site.build.filter(a => a.copy);
for (const [pub, file] of Object.entries(published)) {
  ok(copies.some(a => (pub === file ? [].concat(a.copy).includes(`site/${file}`) && !a.as : a.copy === `site/${file}` && a.as === pub)), `site.json puts site/${file} at ${pub}`);
}
ok(site.nav.map(e => e.href).join() === ',install.html,manager.html,manual.html,devices.html' && site.nav.map(e => e.label).join() === 'About,Installer,Manager,Manual,Devices', 'site.json: the tabs, in order');
// the old addresses keep working (2026-11-27, Device became Manager, Build became Devices): released firmware links
// device.html from the page it embeds, the Wishes site links build.html. Each forwards with its query and #part.
for (const [old, now] of [['device.html', 'manager.html'], ['build.html', 'devices.html']]) {
  const src = `site/moved/${old}`;
  ok(copies.some(a => a.copy === src && a.as === old), `site.json puts ${src} at ${old}`);
  const html = fs.readFileSync(path.join(root, src), 'utf8');
  ok(html.includes(`location.replace("${now}" + location.search + location.hash)`) && html.includes(`url=${now}"`) && /noindex/.test(html), `${old} forwards to ${now} (script and refresh), not indexed`);
  ok(fs.readFileSync(path.join(root, 'scripts', 'site_tree.py'), 'utf8').includes(`"${old}": "${src}"`), `site_tree.py publishes ${src} at ${old}`);
}
// every inline script of every page parses (2026-11-22: an included .js inside an extra <script> pair broke the Install
// page's converter in the browser, "Unexpected token '<'"); module scripts through `node --check` as a module
const vm = require('vm');
const { spawnSync } = require('child_process');
for (const [file] of PAGES) {
  const p = path.join(root, 'site', file);
  if (!fs.existsSync(p)) continue;
  const html = fs.readFileSync(p, 'utf8');
  for (const m of html.matchAll(/<script(\s[^>]*)?>([\s\S]*?)<\/script>/g)) {
    const attrs = m[1] || '', body = m[2];
    if (/\bsrc=/.test(attrs) || !body.trim()) continue;
    let fine = true, why = '';
    try {
      if (/type="module"/.test(attrs)) {
        const r = spawnSync(process.execPath, ['--input-type=module', '--check', '-'], { input: body, encoding: 'utf8' });
        if (r.status !== 0) throw new Error(r.stderr.split('\n').slice(0, 4).join(' '));
      } else new vm.Script(body);
    } catch (e) { fine = false; why = e.message; }
    ok(fine, `${file}: an inline script parses (${why})`);
  }
}
console.log(`site: ${n} checks passed`);
