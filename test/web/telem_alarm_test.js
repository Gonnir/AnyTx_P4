// Web editor: telemetry alarms (ta.N) on the Special functions tab.
let JSDOM; try { ({ JSDOM } = require('jsdom')); } catch (e) { ({ JSDOM } = require('/tmp/fontgen/node_modules/jsdom')); }
const fs = require('fs'), path = require('path');
let html = fs.readFileSync(path.join(__dirname, '../../web/AnyTxCompanion.html'), 'utf8');
html = html.replace(/renderAll\(\);\s*<\/script>/, 'renderAll();\nwindow.__t = { S, link, renderAll, setTab, L, put, readLive, isProfileKey };\n</script>');
const dom = new JSDOM(html, { runScripts: 'dangerously', pretendToBeVisual: true, beforeParse(win) { win.fetch = () => Promise.reject(new Error('no net')); win.scrollTo = () => {}; } });
const w = dom.window, T = w.__t; let fails = 0;
const check = (c, m) => { if (!c) { fails++; console.log('FAIL', m); } else console.log('ok  ', m); };
const dump = ['mode=0', 'out=0', 'mid=0', 'tso=0', 'pio=0', 'pout=0'];
for (let i = 0; i < 12; i++) dump.push(`sf.${i}=0,0,0,0,1,1,0,0,0,0,330,0,30`);
for (let i = 0; i < 4; i++) dump.push(`tm.${i}=0,0,300,1`);
dump.push('ta.0=16,0,-95,0', 'ta.1=0,0,0,0', 'ta.2=0,0,0,0', 'ta.3=0,0,0,0');
T.link.ready = true;
T.link.cmd = async (text) => (text === 'GET' ? { ok: true, lines: dump } : { ok: true, lines: [] });
const alarm = (doc, n) => [...doc.querySelectorAll('#main .card')].find(c => c.querySelector('h3') && c.querySelector('h3').textContent === `Alarm ${n}`);
const labelled = (root, txt) => [...root.querySelectorAll('label')].find(l => l.textContent.startsWith(txt));
(async () => {
  await T.readLive(); T.renderAll(); const doc = w.document;
  T.setTab('sf');
  check(doc.querySelector('#main').textContent.includes('Telemetry alarms'), 'alarm section shown');
  let a1 = alarm(doc, 1), a2 = alarm(doc, 2);
  check(a1 && labelled(a1, 'Sensor').querySelector('select').value === '16', 'alarm 1 reads RSSI');
  check(labelled(a1, 'Threshold (dBm)').querySelector('input').value === '-95', 'alarm 1 threshold -95 dBm');
  check(!labelled(a2, 'Condition'), 'empty alarm shows only the sensor');
  check(![...labelled(a2, 'Sensor').querySelector('select').options].some(o => o.textContent === 'Flight mode' || o.textContent === 'GPS position'), 'text sensors not offered');
  const sel = labelled(a2, 'Sensor').querySelector('select'); sel.value = '1'; sel.dispatchEvent(new w.Event('change'));
  check(T.S.cur['ta.1'] === '1,0,105,0', 'choosing Battery sets the default 10.5 V: ' + T.S.cur['ta.1']);
  a2 = alarm(doc, 2);
  check(labelled(a2, 'Threshold (V, ×10)'), 'threshold labelled in 0.1 V');
  const cond = labelled(a2, 'Condition').querySelector('select'); cond.value = '1'; cond.dispatchEvent(new w.Event('change'));
  const thr = labelled(alarm(doc, 2), 'Threshold').querySelector('input'); thr.value = '5000'; thr.dispatchEvent(new w.Event('change'));
  check(T.S.cur['ta.1'] === '1,1,1000,0', 'threshold clamped to the sensor range: ' + T.S.cur['ta.1']);
  const s2 = labelled(alarm(doc, 2), 'Sensor').querySelector('select'); s2.value = '0'; s2.dispatchEvent(new w.Event('change'));
  check(T.S.cur['ta.1'] === '0,0,0,0', 'none clears the alarm');
  check(T.isProfileKey('ta.0'), 'ta.N is a profile key (saved per model)');
  console.log(fails ? `${fails} FAILED` : 'ALL OK'); process.exit(fails ? 1 : 0);
})();
