// Web backup / restore with the library (radios, the models under them), with the models' home screens (HGET / HBEGIN /
// HDATA / HEND / HDEL) and the panel's settings.
global.__theme = 2;
let JSDOM; try { ({ JSDOM } = require('jsdom')); } catch (e) { ({ JSDOM } = require('/tmp/fontgen/node_modules/jsdom')); }
const fs = require('fs'), path = require('path');
let html = fs.readFileSync(path.join(__dirname, '../../web/AnyTxCompanion.html'), 'utf8');
html = html.replace(/renderAll\(\);\s*<\/script>/, 'renderAll();\nwindow.__t = { S, link, backupAll, restoreDialog, getHome, putHome, refreshLib, renderAll, setTab };\n</script>');
let blob = null;
const dom = new JSDOM(html, { runScripts: 'dangerously', pretendToBeVisual: true, beforeParse(win) {
  win.fetch = () => Promise.reject(new Error('no net')); win.scrollTo = () => {};
  win.URL.createObjectURL = b => { blob = b; return 'blob:x'; }; win.URL.revokeObjectURL = () => {};
  win.HTMLDialogElement && (win.HTMLDialogElement.prototype.showModal = function () { this.open = true; });
  win.HTMLDialogElement && (win.HTMLDialogElement.prototype.close = function () { this.open = false; });
} });
const w = dom.window; const T = w.__t;
let fails = 0; const check = (c, m) => { if (!c) { fails++; console.log('FAIL', m); } else console.log('ok  ', m); };
const HX = 'A703' + '00'.repeat(300);              // a layout in hex (the contents do not matter here)
const sent = []; let nextR = 7, nextM = 30;
T.link.ready = true;
T.link.cmd = async (text) => {
  sent.push(text);
  if (text === 'GET') return { ok: true, lines: ['mode=0', 'out=0', 'mid=0', 'pout=0', 'pio=1', 'cal.0=-32768,0,32767,0'] };
  if (text === 'RLIST') return { ok: true, lines: ['R 0001 FFF0 0000 BUILT-IN', 'R 0002 045E 028E XBOX', 'A 0002 0003'] };
  if (text === 'MLIST 0001') return { ok: true, lines: ['M 0001 0 MODEL 1'] };
  if (text === 'MLIST 0002') return { ok: true, lines: ['M 0001 0 CAR', 'M 0003 1 QUAD'] };
  if (text.startsWith('RGET 0002')) return { ok: true, lines: ['name=XBOX', 'dev=045E,028E', 'pio=0', 'tbtn=3,255,255,255,255,255,255,255,4,255,255,255,255,255,255,255', 'ctl.0=1,0,1,Aileron', 'cal.0=-30000,0,30000,2'] };
  if (text.startsWith('RGET')) return { ok: true, lines: ['name=BUILT-IN', 'dev=FFF0,0000', 'pio=1', 'cal.0=-32768,0,32767,0'] };
  if (text.startsWith('MGET')) return { ok: true, lines: ['name=X', 'mid=0', 'pout=0', 'ex.0=0,1,0,100,0,1,0,0,0,0,1', 'mx.0=0,12,0,100,0,1,0,0,0,0,0,0,0,0,0'] };
  if (text === 'HGET DEF') return { ok: true, lines: ['h=' + HX.slice(0, 96), 'h=' + HX.slice(96)] };
  if (text === 'HGET 0002 0001') return { ok: true, lines: ['none'] };
  if (text.startsWith('HGET')) return { ok: true, lines: ['h=' + HX] };
  if (text === 'UGET') return { ok: true, lines: ['u.bright=70', 'u.dim=10,3', 'u.theme=' + (global.__theme ?? 2), 'u.bat=2,3600,3400,1012', 'u.batsnd=77,78', 'u.fx=1'] };
  if (text === 'REND') { const b = [...sent].reverse().find(t => t.startsWith('RBEGIN')); const id = parseInt(b.split(' ')[1], 16) || nextR++; return { ok: true, lines: ['id=' + id.toString(16).padStart(4, '0').toUpperCase()] }; }
  if (text === 'MEND') { const b = [...sent].reverse().find(t => t.startsWith('MBEGIN')); const id = parseInt(b.split(' ')[2], 16) || nextM++; return { ok: true, lines: ['id=' + id.toString(16).padStart(4, '0').toUpperCase()] }; }
  return { ok: true, lines: [] };
};
const rd = b => new Promise(r => { const f = new w.FileReader(); f.onload = () => r(f.result); f.readAsText(b); });
(async () => {
  await T.refreshLib();
  check(T.S.lib.radios.length === 2 && T.S.lib.radios[1].models.length === 2 && T.S.lib.active.r === 2 && T.S.lib.active.m === 3, 'library: 2 radios, the XBOX one has 2 models, QUAD running');
  T.setTab('library'); const doc = w.document;
  check(doc.querySelector('#main').textContent.includes('USB 045E:028E') && doc.querySelector('#main').textContent.includes('RUNNING'), 'library page shows the binding and the running model');
  await T.backupAll(); await new Promise(r => setTimeout(r, 50));
  check(blob, 'backup downloaded');
  const j = JSON.parse(await rd(blob));
  check(j.version === 2 && j.home === HX, 'backup v2 with the default home layout');
  check(j.radios.length === 2 && j.radios[1].vid === 0x045E && j.radios[1].data['ctl.0'] === '1,0,1,Aileron' && j.radios[1].models.length === 2, 'radios with their data and models');
  check(j.radios[1].models[0].home === null && j.radios[1].models[1].home === HX && j.radios[1].models[0].data['ex.0'], 'each model has its own layout (or null = default) and its data');
  check(j.live.pio === '1' && j.global.mode === '0' && !('pio' in j.global), 'the live radio key is not global');
  check(j.panel && j.panel['u.bright'] === '70' && Object.keys(j.panel).length === 6, 'backup has the panel settings');
  // old firmware (does not know HGET): the backup works, without home
  const old = T.link.cmd; T.link.cmd = async t => t.startsWith('HGET') || t === 'UGET' ? { ok: false, msg: 'unknown command', lines: [] } : old(t);
  blob = null; await T.backupAll(); await new Promise(r => setTimeout(r, 50));
  const j2 = JSON.parse(await rd(blob)); check(!('home' in j2) && !('home' in j2.radios[0].models[0]), 'old firmware: backup without home layouts');
  T.link.cmd = old;
  // restore with overwriting: the existing radio and model under their own numbers, the rest are new
  j.radios[1].models.push({ id: 9, name: 'boat', data: { mid: '3' } });
  sent.length = 0;
  T.restoreDialog(j, 'x.json'); await new Promise(r => setTimeout(r, 20));
  const dlg = [...doc.querySelectorAll('dialog')].pop();
  check([...dlg.querySelectorAll('input[type=checkbox]')].length >= 5, 'restore dialog has the checkboxes');
  [...dlg.querySelectorAll('button')].find(b => b.textContent === 'Restore').click();
  for (let i = 0; i < 200 && !sent.includes('HBEGIN DEF'); i++) await new Promise(r => setTimeout(r, 20));
  await new Promise(r => setTimeout(r, 300));
  check(sent.includes('RBEGIN 0002 045E 028E XBOX') && sent.includes('RSET ctl.0=1,0,1,Aileron'), 'radio overwritten in place, with its controls');
  check(sent.includes('MBEGIN 0002 0003 X') && sent.includes('MBEGIN 0002 0000 BOAT'), 'existing model overwritten, a new one added (name in capitals)');
  check(!sent.some(t => t.startsWith('MSET pio') || t.startsWith('RSET mid') || t.startsWith('RSET ex.')), 'radio and model keys go to their own upload');
  check(sent.includes('HDEL 0002 0001'), 'model without own layout: HDEL');
  const i0 = sent.indexOf('HBEGIN 0002 0003'); check(i0 > 0, 'model layout: HBEGIN');
  const data = sent.slice(i0 + 1).filter(t => t.startsWith('HDATA ')).slice(0, Math.ceil(HX.length / 128)).map(t => t.slice(6)).join('');
  check(data === HX, 'HDATA chunks rebuild the layout exactly'); check(sent.slice(i0).every(t => t.length < 160), 'every line fits the 160-char limit');
  check(sent.lastIndexOf('MEND', i0) > sent.lastIndexOf('MBEGIN 0002 0003', i0), 'layout sent after the model itself');
  check(sent.includes('HBEGIN DEF'), 'default layout restored with the settings');
  const us = sent.filter(t => t.startsWith('USET ')); check(us.length === 6 && us.includes('USET u.bat=2,3600,3400,1012'), 'panel settings restored (USET)');
  check(sent.indexOf('UGET') >= 0 && sent.indexOf('UGET') < sent.indexOf(us[0]), 'current theme read before restoring');
  // without overwriting every radio is new
  sent.length = 0;
  T.restoreDialog({ format: 'AnyTxCompanion', version: 2, radios: [j.radios[1]] }, 'y.json'); await new Promise(r => setTimeout(r, 20));
  const d2 = [...doc.querySelectorAll('dialog')].pop(); const cbs = [...d2.querySelectorAll('input[type=checkbox]')];
  cbs[cbs.length - 1].checked = false;
  [...d2.querySelectorAll('button')].find(b => b.textContent === 'Restore').click();
  for (let i = 0; i < 200 && sent.filter(t => t === 'MEND').length < 3; i++) await new Promise(r => setTimeout(r, 20));
  check(sent.includes('RBEGIN 0000 045E 028E XBOX') && sent.filter(t => /^MBEGIN 0007 0000 /.test(t)).length === 3, 'without overwrite: a new radio (id 7) with 3 new models');
  console.log(fails ? `${fails} FAILED` : 'ALL OK'); process.exit(fails ? 1 : 0);
})().catch(e => { console.log('ERR', e); process.exit(1); });
