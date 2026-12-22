// Web editor: free mixes (mx.N) on the Channels tab, and Say value in Special functions.
let JSDOM; try { ({ JSDOM } = require('jsdom')); } catch (e) { ({ JSDOM } = require('/tmp/fontgen/node_modules/jsdom')); }
const fs = require('fs'), path = require('path');
let html = fs.readFileSync(path.join(__dirname, '../../web/AnyTxCompanion.html'), 'utf8');
html = html.replace(/renderAll\(\);\s*<\/script>/, 'renderAll();\nwindow.__t = { S, link, renderAll, setTab, L, put, readLive, isProfileKey };\n</script>');
const dom = new JSDOM(html, { runScripts: 'dangerously', pretendToBeVisual: true, beforeParse(win) { win.fetch = () => Promise.reject(new Error('no net')); win.scrollTo = () => {}; } });
const w = dom.window, T = w.__t; let fails = 0;
const check = (c, m) => { if (!c) { fails++; console.log('FAIL', m); } else console.log('ok  ', m); };
const dump = ['mode=0', 'out=0', 'mid=0', 'tso=0', 'pio=0', 'pout=0'];
for (let i = 0; i < 16; i++) dump.push(`ch.${i}=0,0,100,0,0,1,0,255,255,5`, `ch.${i}.cv=-100,-50,0,50,100`, `ch.${i}.s0=1,${i},100,2,0`, `ch.${i}.s1=0,0,100,2,0`, `ch.${i}.s2=0,0,100,2,0`);
for (let i = 0; i < 12; i++) dump.push(`sf.${i}=0,0,0,0,1,1,0,0,0,0,330,0,30`);
for (let i = 0; i < 4; i++) dump.push(`tm.${i}=0,0,300,1`);
dump.push('mx.0=7,3,0,50,0,2,4,0');
for (let i = 1; i < 16; i++) dump.push(`mx.${i}=0,0,0,0,0,0,0,0`);
T.link.ready = true;
T.link.cmd = async (text) => (text === 'GET' ? { ok: true, lines: dump } : { ok: true, lines: [] });
const card = (doc, n) => [...doc.querySelectorAll('#main .card')].find(c => c.querySelector('h3') && c.querySelector('h3').textContent.replace('Clear', '') === n);
const field = (root, txt) => { const l = [...root.querySelectorAll('label')].find(l => l.firstChild && l.firstChild.textContent.trim() === txt); return l && l.querySelector('select,input'); };
const change = (el, v) => { if (el.type === 'checkbox') el.checked = v; else el.value = String(v); el.dispatchEvent(new w.Event('change')); };
(async () => {
  await T.readLive(); T.renderAll(); const doc = w.document;
  T.setTab('channels');
  check(doc.querySelector('#main').textContent.includes('Mixes'), 'mixes section shown');
  const m1 = card(doc, 'Mix 1');
  check(m1 && field(m1, 'Source').value === '3' && field(m1, 'Source item').value === '0' && field(m1, 'Into channel').value === '7', 'mix 1 reads CH1 into CH8');
  check(field(m1, 'Switch').value === '4' && field(m1, 'Only when').value === '2', 'mix 1 switch Button 5');
  change(field(card(doc, 'Mix 2'), 'Source'), 11);
  check(T.S.cur['mx.1'] === '0,11,0,100,0,0,0,0', 'new line: fixed 100% into CH1: ' + T.S.cur['mx.1']);
  change(field(card(doc, 'Mix 2'), 'Mode'), 2); change(field(card(doc, 'Mix 2'), 'Weight %'), 250);
  check(T.S.cur['mx.1'] === '0,11,0,100,0,0,0,2', 'replace mode, weight clamped to 100: ' + T.S.cur['mx.1']);
  change(field(card(doc, 'Mix 1'), 'Only when'), 0);
  check(T.S.cur['mx.0'] === '7,3,0,50,0,0,0,0', 'always: switch cleared: ' + T.S.cur['mx.0']);
  change(field(card(doc, 'Mix 1'), 'Source'), 0);
  check(T.S.cur['mx.0'] === '0,0,0,0,0,0,0,0', 'None clears the line');
  check(T.isProfileKey('mx.4'), 'mx.N saved per model');
  // Say value a speciális funkciókban
  T.setTab('sf');
  const sf = [...doc.querySelectorAll('#main .card')].find(c => c.textContent.startsWith('Row 1'));
  change(field(sf, 'Function'), 10);
  check(T.S.cur['sf.0'].split(',')[6] === '1', 'Say value picks Battery as the sensor: ' + T.S.cur['sf.0']);
  const sf2 = [...doc.querySelectorAll('#main .card')].find(c => c.textContent.startsWith('Row 1'));
  check(field(sf2, 'Say sensor') && field(sf2, 'Repeat every (s, 0 = once)'), 'Say sensor and repeat fields');
  console.log(fails ? `${fails} FAILED` : 'ALL OK'); process.exit(fails ? 1 : 0);
})();
