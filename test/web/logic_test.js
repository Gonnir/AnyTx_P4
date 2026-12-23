// Web editor: logic switches (ls.N) on the Logic switches tab, and "Logic switch" as a source.
let JSDOM; try { ({ JSDOM } = require('jsdom')); } catch (e) { ({ JSDOM } = require('/tmp/fontgen/node_modules/jsdom')); }
const fs = require('fs'), path = require('path');
let html = fs.readFileSync(path.join(__dirname, '../../web/AnyTxCompanion.html'), 'utf8');
html = html.replace(/renderAll\(\);\s*<\/script>/, 'renderAll();\nwindow.__t = { S, link, renderAll, setTab, L, put, readLive, isProfileKey, lsFix };\n</script>');
const dom = new JSDOM(html, { runScripts: 'dangerously', pretendToBeVisual: true, beforeParse(win) { win.fetch = () => Promise.reject(new Error('no net')); win.scrollTo = () => {}; } });
const w = dom.window, T = w.__t; let fails = 0;
const check = (c, m) => { if (!c) { fails++; console.log('FAIL', m); } else console.log('ok  ', m); };
const dump = ['mode=0', 'out=0', 'mid=0', 'tso=0', 'pio=0', 'pout=0'];
for (let i = 0; i < 12; i++) dump.push(`sf.${i}=0,0,0,0,1,1,0,0,0,0,330,0,30`);
for (let i = 0; i < 4; i++) dump.push(`tm.${i}=0,0,300,1`);
dump.push('ls.0=2,9,1,0,0,0,0,0,105,0,0,0');
for (let i = 1; i < 16; i++) dump.push(`ls.${i}=0,0,0,0,0,0,0,0,0,0,0,0`);
T.link.ready = true;
T.link.cmd = async (text) => (text === 'GET' ? { ok: true, lines: dump } : { ok: true, lines: [] });
const card = (doc, n) => [...doc.querySelectorAll('#main .card')].find(c => c.querySelector('h3') && c.querySelector('h3').textContent.replace('Clear', '') === n);
const field = (root, txt) => { const l = [...root.querySelectorAll('label')].find(l => l.firstChild && l.firstChild.textContent.trim() === txt) || [...root.querySelectorAll('label')].find(l => l.textContent.startsWith(txt)); return l && l.querySelector('select,input'); };
const change = (el, v) => { if (el.type === 'checkbox') el.checked = v; else el.value = String(v); el.dispatchEvent(new w.Event('change')); };
(async () => {
  await T.readLive(); T.renderAll(); const doc = w.document;
  T.setTab('logic');
  check(doc.querySelector('#main h2').textContent === 'Logic switches', 'logic switch tab shown');
  let c1 = card(doc, 'L1');
  check(c1 && field(c1, 'Function').value === '2' && field(c1, 'a').value === '9,1', 'L1 reads Battery < x');
  check(field(c1, 'x (V ×10)') && field(c1, 'x (V ×10)').value === '105', 'L1 threshold 105 in 0.1 V');
  // L2: AND between Button 2 and L1, with b negated
  change(field(card(doc, 'L2'), 'Function'), 7);
  check(T.S.cur['ls.1'] === '7,2,0,2,1,0,0,0,0,0,0,0', 'AND defaults to Button 1 / Button 2: ' + T.S.cur['ls.1']);
  change(field(card(doc, 'L2'), 'b'), '8,0'); change(field(card(doc, 'L2'), 'Invert b'), true);
  check(T.S.cur['ls.1'] === '7,2,0,8,0,2,0,0,0,0,0,0', 'b = !L1: ' + T.S.cur['ls.1']);
  // L3: timer; the b/a fields disappear, the times get defaults
  change(field(card(doc, 'L3'), 'Function'), 11);
  check(T.S.cur['ls.2'] === '11,0,0,0,0,0,0,0,5,5,0,0', 'timer defaults 0.5 s / 0.5 s: ' + T.S.cur['ls.2']);
  check(!field(card(doc, 'L3'), 'a') && field(card(doc, 'L3'), 'On time'), 'timer shows on/off times only');
  // |a| > x: the threshold cannot be negative
  change(field(card(doc, 'L4'), 'Function'), 3); const x4 = field(card(doc, 'L4'), 'x (%)'); change(x4, -40);
  check(T.S.cur['ls.3'].split(',')[8] === '0', '|a| > x clamps x to 0..100: ' + T.S.cur['ls.3']);
  // when L1's sensor changes, x goes into the sensor's range
  change(field(card(doc, 'L1'), 'a'), '9,16');
  check(T.S.cur['ls.0'] === '2,9,16,0,0,0,0,0,-100,0,0,0', 'RSSI: x gets the sensor default (-100 dBm): ' + T.S.cur['ls.0']);
  change(field(card(doc, 'L1'), 'Function'), 0);
  check(T.S.cur['ls.0'] === '0,0,0,0,0,0,0,0,0,0,0,0', 'None clears the switch');
  // as a source: SF trigger and channel
  // new operand kinds: input, trim, GV (a GV's x is ±1024)
  change(field(card(doc, 'L5'), 'Function'), 1); change(field(card(doc, 'L5'), 'a'), '14,2'); change(field(card(doc, 'L5'), 'x (value)'), 900);
  check(T.S.cur['ls.4'] === '1,14,2,0,0,0,0,0,900,0,0,0', 'GV3 > 900: ' + T.S.cur['ls.4']);
  check([...field(card(doc, 'L5'), 'a').querySelectorAll('optgroup')].map(g => g.label).join('|') === 'Inputs|Sticks & axes|Channels (previous cycle)|Virtual axes|Panel pots|Trims|Global variables|Telemetry|Timers', 'analog kinds as on the panel');
  T.setTab('sf');
  const sf = [...doc.querySelectorAll('#main .card')].find(c => c.textContent.startsWith('Row 1'));
  change(field(sf, 'Function'), 1);
  change(field([...doc.querySelectorAll('#main .card')].find(c => c.textContent.startsWith('Row 1')), 'Trigger source'), 8);
  const sf2 = [...doc.querySelectorAll('#main .card')].find(c => c.textContent.startsWith('Row 1'));
  check(field(sf2, 'Logic switch') && [...field(sf2, 'Logic switch').options].length === 16, 'SF trigger offers L1..L16');
  check(T.isProfileKey('ls.3'), 'ls.N saved per model');
  check(T.lsFix([7, 1, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0]).join(',') === '7,2,0,2,0,0,0,0,0,0,0,0', 'lsFix replaces an analog operand in AND');
  console.log(fails ? `${fails} FAILED` : 'ALL OK'); process.exit(fails ? 1 : 0);
})();
