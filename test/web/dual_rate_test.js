// Web editor: the Dual rate switch on a channel (rate 2 fields only when it is on) and the Dual rate special function.
// Needs jsdom (NODE_PATH or the path below).
let JSDOM; try { ({ JSDOM } = require('jsdom')); } catch (e) { ({ JSDOM } = require('/tmp/fontgen/node_modules/jsdom')); }
const fs = require('fs'), path = require('path');
let html = fs.readFileSync(path.join(__dirname, '../../web/AnyTxCompanion.html'), 'utf8');
html = html.replace(/renderAll\(\);\s*<\/script>/, 'renderAll();\nwindow.__t = { S, link, renderAll, setTab, L, put, readLive };\n</script>');
const dom = new JSDOM(html, { runScripts: 'dangerously', pretendToBeVisual: true, beforeParse(win) { win.fetch = () => Promise.reject(new Error('no net')); win.scrollTo = () => {}; } });
const w = dom.window, T = w.__t; let fails = 0;
const check = (c, m) => { if (!c) { fails++; console.log('FAIL', m); } else console.log('ok  ', m); };
const dump = ['mode=0', 'out=0', 'mid=0', 'tso=0', 'pio=0', 'pout=0'];
for (let i = 0; i < 16; i++) {
  dump.push(`ch.${i}=1,0,0,100,0,0,0,255,255,1`, `ch.${i}.cv=-100,-50,0,50,100`, `ch.${i}.dr=0,100,0,0`, `ch.${i}.dcv=-100,-50,0,50,100`);
  for (let k = 0; k < 3; k++) dump.push(`ch.${i}.s${k}=0,0,100,2,0`);
}
for (let i = 0; i < 12; i++) dump.push(`sf.${i}=0,0,0,0,1,1,0,0,0,0,330,0,30`);
for (let i = 0; i < 4; i++) dump.push(`tm.${i}=0,0,300,1`);
T.link.ready = true;
T.link.cmd = async (text) => (text === 'GET' ? { ok: true, lines: dump } : { ok: true, lines: [] });
const card = (doc, n) => [...doc.querySelectorAll('#main details.card')].find(c => c.querySelector('summary').textContent.startsWith(`CH${n}`));
const labelled = (root, txt) => [...root.querySelectorAll('label')].find(l => l.textContent.startsWith(txt));
(async () => {
  await T.readLive(); T.renderAll(); const doc = w.document;
  T.setTab('channels');
  let c1 = card(doc, 1);
  check(c1.textContent.includes('Dual rate on this channel'), 'channel shows the Dual rate switch');
  check(!c1.textContent.includes('Rate 2 weight'), 'rate 2 fields hidden while dual rate is off');
  const sw = labelled(c1, 'Dual rate on this channel').querySelector('input'); sw.checked = true; sw.dispatchEvent(new w.Event('change'));
  c1 = card(doc, 1);
  check(T.S.cur['ch.0.dr'].split(',')[0] === '1', 'switch writes ch.0.dr: ' + T.S.cur['ch.0.dr']);
  check(c1.textContent.includes('Rate 2 weight') && c1.textContent.includes('Rate 2 expo'), 'rate 2 weight and expo shown when on');
  check(c1.textContent.includes('No “Dual rate” special function'), 'warns that no function switches it yet');
  const cv = labelled(c1, 'Rate 2: use 5-point curve').querySelector('input'); cv.checked = true; cv.dispatchEvent(new w.Event('change'));
  c1 = card(doc, 1);
  check(!c1.textContent.includes('Rate 2 expo') && c1.textContent.includes('Rate 2 output at input +100%'), 'curve replaces expo');
  check(c1.querySelectorAll('svg.curve').length === 2, 'two response previews (rate 1 and rate 2)');
  check(c1.querySelector('summary').textContent.includes('dual rate'), 'summary marks dual rate');
  // special function: Dual rate, all channels
  T.setTab('sf');
  const row = [...doc.querySelectorAll('#main .card')].find(c => c.querySelector('h3') && c.querySelector('h3').textContent.startsWith('Row 1'));
  const fsel = row.querySelector('select'); fsel.value = '9'; fsel.dispatchEvent(new w.Event('change'));
  const row2 = [...doc.querySelectorAll('#main .card')].find(c => c.querySelector('h3') && c.querySelector('h3').textContent.startsWith('Row 1'));
  const chSel = labelled(row2, 'Switches channel').querySelector('select');
  check([...chSel.options][0].textContent === 'All channels' && chSel.options.length === 17, 'channel list has All channels + 16');
  chSel.value = '16'; chSel.dispatchEvent(new w.Event('change'));
  check(T.S.cur['sf.0'].split(',')[0] === '9' && T.S.cur['sf.0'].split(',')[6] === '16', 'sf.0 = Dual rate, all channels: ' + T.S.cur['sf.0']);
  check(doc.querySelector('#main').textContent.includes('use their rate 2'), 'note: channels with dual rate will switch');
  T.setTab('channels');
  check(!card(doc, 1).textContent.includes('No “Dual rate” special function'), 'channel warning gone once a function switches it');
  console.log(fails ? `${fails} FAILED` : 'ALL OK'); process.exit(fails ? 1 : 0);
})();
