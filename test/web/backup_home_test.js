// Webes mentés / visszaállítás: a kezdőképernyő-elrendezés (HGET / HBEGIN / HDATA / HEND / HDEL) is benne van.
global.__theme = 2;
const { JSDOM } = require('/tmp/fontgen/node_modules/jsdom');
const fs = require('fs');
let html = fs.readFileSync('/home/claude/anytx_p4/web/AnyTxCompanion.html', 'utf8');
html = html.replace(/renderAll\(\);\s*<\/script>/, 'renderAll();\nwindow.__t = { S, link, backupAll, restoreDialog, getHome, putHome };\n</script>');
let blob = null;
const dom = new JSDOM(html, { runScripts: 'dangerously', pretendToBeVisual: true, beforeParse(win) {
  win.fetch = () => Promise.reject(new Error('no net')); win.scrollTo = () => {};
  win.URL.createObjectURL = b => { blob = b; return 'blob:x'; }; win.URL.revokeObjectURL = () => {};
  win.HTMLDialogElement && (win.HTMLDialogElement.prototype.showModal = function () { this.open = true; });
  win.HTMLDialogElement && (win.HTMLDialogElement.prototype.close = function () { this.open = false; });
} });
const w = dom.window; const T = w.__t;
let fails = 0; const check = (c, m) => { if (!c) { fails++; console.log('FAIL', m); } else console.log('ok  ', m); };
const HX = 'A703' + '00'.repeat(300);              // egy elrendezés hexben (a tartalom itt mindegy)
const sent = [];
T.link.ready = true;
T.link.cmd = async (text) => {
  sent.push(text);
  if (text === 'GET') return { ok: true, lines: ['mode=0', 'out=0', 'mid=0', 'pout=0'] };
  if (text === 'PLIST') return { ok: true, lines: ['P FFF0 0000 CAR', 'P FFF0 0002 JOYSTICK', 'A FFF0 0002'] };
  if (text.startsWith('PGET')) return { ok: true, lines: ['name=X', 'mid=0', 'pout=0'] };
  if (text === 'HGET DEF') return { ok: true, lines: ['h=' + HX.slice(0, 96), 'h=' + HX.slice(96)] };
  if (text === 'HGET FFF0 0000') return { ok: true, lines: ['none'] };
  if (text === 'HGET FFF0 0002') return { ok: true, lines: ['h=' + HX] };
  if (text === 'UGET') return { ok: true, lines: ['u.bright=70', 'u.dim=10,3', 'u.theme=' + (global.__theme ?? 2), 'u.bat=2,3600,3400,1012', 'u.batsnd=77,78', 'u.fx=1'] };
  return { ok: true, lines: [] };
};
(async () => {
  await T.backupAll(); await new Promise(r => setTimeout(r, 50));
  check(blob, 'backup downloaded');
  const rd = b => new Promise(r => { const f = new w.FileReader(); f.onload = () => r(f.result); f.readAsText(b); });
  const j = JSON.parse(await rd(blob));
  check(j.home === HX, 'backup has the default home layout');
  check(j.profiles.length === 2 && j.profiles[0].home === null && j.profiles[1].home === HX, 'each profile has its own layout (or null = default)');
  check(j.panel && j.panel['u.bright'] === '70' && j.panel['u.bat'] === '2,3600,3400,1012' && Object.keys(j.panel).length === 6, 'backup has the panel settings');
  // régi firmware (nem ismeri a HGET-et): a mentés működik, home nélkül
  const old = T.link.cmd; T.link.cmd = async t => t.startsWith('HGET') || t === 'UGET' ? { ok: false, msg: 'unknown command', lines: [] } : old(t);
  blob = null; await T.backupAll(); await new Promise(r => setTimeout(r, 50));
  const j2 = JSON.parse(await rd(blob)); check(!('home' in j2) && !('home' in j2.profiles[0]), 'old firmware: backup without home layouts');
  T.link.cmd = old;
  // visszaállítás
  sent.length = 0;
  T.restoreDialog(j, 'x.json'); await new Promise(r => setTimeout(r, 20));
  const doc = w.document; const dlg = [...doc.querySelectorAll('dialog')].pop();
  const gl = [...dlg.querySelectorAll('input[type=checkbox]')]; check(gl.length >= 4, 'restore dialog has the checkboxes');
  const btn = [...dlg.querySelectorAll('button')].find(b => b.textContent === 'Restore'); btn.click();
  for (let i = 0; i < 100 && !sent.includes('HEND'); i++) await new Promise(r => setTimeout(r, 20));
  await new Promise(r => setTimeout(r, 300));
  const s = sent.join('\n');
  check(sent.includes('HDEL FFF0 0000'), 'profile without own layout: HDEL');
  const i0 = sent.indexOf('HBEGIN FFF0 0002'); check(i0 > 0, 'profile layout: HBEGIN');
  const data = sent.slice(i0 + 1).filter(t => t.startsWith('HDATA ')).slice(0, Math.ceil(HX.length / 128)).map(t => t.slice(6)).join('');
  check(data === HX, 'HDATA chunks rebuild the layout exactly'); check(sent.slice(i0).every(t => t.length < 160), 'every line fits the 160-char limit');
  check(sent.indexOf('PEND') < i0, 'layout sent after the profile itself');
  check(sent.includes('HBEGIN DEF'), 'default layout restored with the settings');
  const us = sent.filter(t => t.startsWith('USET ')); check(us.length === 6 && us.includes('USET u.bat=2,3600,3400,1012'), 'panel settings restored (USET)');
  check(sent.indexOf('UGET') >= 0 && sent.indexOf('UGET') < sent.indexOf(us[0]), 'current theme read before restoring');
  console.log(fails ? `${fails} FAILED` : 'ALL OK'); process.exit(fails ? 1 : 0);
})().catch(e => { console.log('ERR', e); process.exit(1); });
