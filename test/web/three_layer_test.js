// Web editor, EdgeTX-style model: Inputs (ex.N), Mixes (mx.N), Outputs (out.N), Curves (cv.N), GVs (gv.N), Trims, Controls (ctl.N),
// the Adjust GV special function; and what is written: SET for the live model, MBEGIN / MSET / MEND (all keys) for a saved one.
let JSDOM; try { ({ JSDOM } = require('jsdom')); } catch (e) { ({ JSDOM } = require('/tmp/fontgen/node_modules/jsdom')); }
const fs = require('fs'), path = require('path');
let html = fs.readFileSync(path.join(__dirname, '../../web/AnyTxCompanion.html'), 'utf8');
html = html.replace(/renderAll\(\);\s*<\/script>/, 'renderAll();\nwindow.__t = { S, link, renderAll, setTab, L, readLive, refreshLib, writeChanges, editStored, isRadioKey, isModelKey, cvAt, cvGet, crvExpo, crvApply, opName };\n</script>');
const dom = new JSDOM(html, { runScripts: 'dangerously', pretendToBeVisual: true, beforeParse(win) { win.fetch = () => Promise.reject(new Error('no net')); win.scrollTo = () => {}; } });
const w = dom.window, T = w.__t; let fails = 0;
const check = (c, m) => { if (!c) { fails++; console.log('FAIL', m); } else console.log('ok  ', m); };
const dump = ['mode=0', 'out=0', 'mid=0', 'tso=0', 'pio=0', 'pout=0', 'trim=0,0,0,0,0,0,0,0,1', 'tbtn=' + Array(16).fill(255).join(','),
  'ctl.0=1,0,1,Aileron', 'ctl.1=1,1,2,Elevator', 'ctl.2=2,4,0,Arm', 'in.0.name=Ail', 'in.1.name=Ele',
  'ex.0=0,1,0,100,0,1,0,0,0,0,1', 'ex.1=1,1,1,-100,0,1,0,0,0,0,2', 'mx.0=0,12,0,100,0,1,0,0,0,0,0,0,0,0,0', 'mx.1=1,12,1,100,0,1,0,0,0,0,0,0,0,0,0'];
for (let i = 0; i < 16; i++) dump.push(`cal.${i}=-32768,0,32767,0`, `out.${i}=0,-100,100,0,0,0,0`, `out.${i}.name=`, `cv.${i}=0,0,5,-100,-50,0,50,100`, `cv.${i}.name=`, `ls.${i}=0,0,0,0,0,0,0,0,0,0,0,0`);
for (let i = 0; i < 9; i++) dump.push(`gv.${i}=0,-1024,1024,0,0`, `gv.${i}.name=`);
for (let i = 0; i < 12; i++) dump.push(`sf.${i}=0,0,0,0,1,1,0,0,0,0,330,0,30`);
for (let i = 0; i < 4; i++) dump.push(`tm.${i}=0,0,300,1`, `ta.${i}=0,0,0,0`);
const sent = [];
T.link.ready = true;
T.link.cmd = async (text) => {
  sent.push(text);
  if (text === 'GET') return { ok: true, lines: dump };
  if (text === 'RLIST') return { ok: true, lines: ['R 0001 FFF0 0000 PAD', 'A 0001 0002'] };
  if (text === 'MLIST 0001') return { ok: true, lines: ['M 0002 0 PLANE'] };
  if (text === 'RGET 0001') return { ok: true, lines: ['name=PAD', 'dev=FFF0,0000', ...dump.filter(l => T.isRadioKey(l.split('=')[0]))] };
  if (text === 'MGET 0001 0002') return { ok: true, lines: ['name=PLANE', ...dump.filter(l => T.isModelKey(l.split('=')[0]))] };
  if (text === 'MEND') return { ok: true, lines: ['id=0002'] };
  return { ok: true, lines: [] };
};
const main = () => w.document.querySelector('#main');
const cards = () => [...main().querySelectorAll('.card')];
const cardOf = t => cards().find(c => (c.querySelector('summary,h3') || {}).textContent?.startsWith(t));
const field = (root, txt) => { const l = [...root.querySelectorAll('label')].find(l => l.firstChild && l.firstChild.textContent.trim() === txt); return l && l.querySelector('select,input'); };
const fieldAll = (root, txt) => [...root.querySelectorAll('label')].filter(l => l.firstChild && l.firstChild.textContent.trim() === txt).map(l => l.querySelector('select,input'));
const change = (el, v) => { if (el.type === 'checkbox') el.checked = v; else el.value = String(v); el.dispatchEvent(new w.Event('change')); };
const btn = (root, t) => [...root.querySelectorAll('button')].find(b => b.textContent === t);
(async () => {
  // ── curve maths = the firmware's (test_model.cpp) ──
  check(T.crvExpo(512, 50) === 320 && T.crvExpo(1024, 50) === 1024 && T.crvExpo(-512, 50) === -320, 'expo like EdgeTX');
  check(T.crvApply(1024, 0, 50) === 512 && T.crvApply(-1024, 0, 50) === -1024, 'differential');
  const c3 = { t: 0, s: 0, p: 3, y: [-100, 0, 60], x: [] }; check(Math.abs(T.cvAt(c3, 1024) - 614) <= 1 && Math.abs(T.cvAt(c3, 512) - 307) <= 1, '3-point curve');
  const cc = { t: 1, s: 0, p: 3, y: [-100, 50, 100], x: [-50] }; check(Math.abs(T.cvAt(cc, -512) - 512) <= 1, 'custom x');
  const cs = { ...cc, s: 1 }; const sv = T.cvAt(cs, -256); check(sv !== T.cvAt(cc, -256) && sv > 512 && sv < 1024, 'smooth curve');

  await T.readLive(); await T.refreshLib(); T.renderAll();
  // ── Inputs ──
  T.setTab('inputs');
  let i1 = cardOf('I1 Ail');
  check(i1 && main().textContent.includes('Aileron (Axis 1)'), 'input I1 named, source shown with the taught name');
  check(field(i1, 'Source').value === '1,0' && field(i1, 'Trim').value === '1', 'I1 line: Axis 1, trim T1');
  check([...field(i1, 'Trim').options].map(o => o.textContent)[1] === 'T1 (Aileron)', 'trim list names the owner control');
  btn(i1, 'Add line').click();
  check(T.S.cur['ex.1'] === '0,1,0,100,0,1,0,0,0,0,0' && T.S.cur['ex.2'] === '1,1,1,-100,0,1,0,0,0,0,2', 'new line goes after I1’s line, the others move down');
  i1 = cardOf('I1 Ail'); const sw = fieldAll(i1, 'Switch')[0];
  change(sw, '2,4'); check(T.S.cur['ex.0'].split(',').slice(7, 9).join(',') === '2,4', 'first line only when Arm (Button 5)');
  i1 = cardOf('I1 Ail'); change(fieldAll(i1, 'Invert the switch')[0], true); check(T.S.cur['ex.0'].split(',')[9] === '1', 'switch inverted');
  i1 = cardOf('I1 Ail'); const wm = fieldAll(i1, 'Weight')[1].closest('.wv').querySelector('select');
  change(wm, 2); check(T.S.cur['ex.1'].split(',')[3] === '1002', 'second line weight = GV2');
  i1 = cardOf('I1 Ail'); change(fieldAll(i1, 'Curve')[1], 1); check(T.S.cur['ex.1'].split(',').slice(5, 7).join(',') === '1,30', 'curve kind Expo, 30 %');
  i1 = cardOf('I1 Ail'); change(fieldAll(i1, 'Curve')[1], 4); check(T.S.cur['ex.1'].split(',').slice(5, 7).join(',') === '3,1', 'curve kind Curve: CV1');
  i1 = cardOf('I1 Ail'); btn(i1.querySelectorAll('.line')[1], '↑').click();
  check(T.S.cur['ex.0'].startsWith('0,1,0,1002') && T.S.cur['ex.1'].startsWith('0,1,0,100,0,1,0,2,4'), 'move up swaps the two I1 lines');
  i1 = cardOf('I1 Ail'); btn(i1.querySelectorAll('.line')[0], 'Delete').click();
  check(T.S.cur['ex.0'].startsWith('0,1,0,100,0,1,0,2,4') && T.S.cur['ex.1'].startsWith('1,') && T.S.cur['ex.2'] === undefined, 'delete compacts the table');
  check(!fieldAll(cardOf('I1 Ail'), 'Source')[0].querySelector('optgroup[label="Inputs"]'), 'an input line cannot use an input');
  // ── Mixes ──
  T.setTab('mixes');
  let m3 = cardOf('CH3'); btn(m3, 'Add line').click();
  check(T.S.cur['mx.2'] === '2,12,2,100,0,1,0,0,0,0,0,0,0,0,0', 'CH3 gets I3 at the end');
  m3 = cardOf('CH3'); change(field(m3, 'Source'), '2,4');
  m3 = cardOf('CH3'); change(field(m3, 'Toggle (each press flips it)'), true); change(field(cardOf('CH3'), 'Multiplex'), 2);
  change(field(cardOf('CH3'), 'Weight').closest('.wv').querySelector('input'), 600); change(field(cardOf('CH3'), 'Slow up (0.1 s)'), 15); change(field(cardOf('CH3'), 'Include trim'), false);
  check(T.S.cur['mx.2'] === '2,2,4,500,0,1,0,0,0,6,2,0,0,15,0', 'CH3: Arm toggle, Replace, weight clamped to 500 %, slow 1.5 s, no trim: ' + T.S.cur['mx.2']);
  change(field(cardOf('CH3'), 'Source'), '12,0'); check((+T.S.cur['mx.2'].split(',')[9] & 4) === 0, 'toggle dropped for an analog source');
  check(cardOf('CH1').textContent.includes('I1 Ail') && field(cardOf('CH3'), 'Source').querySelector('optgroup[label="Channels (previous cycle)"]'), 'mix sources: named inputs and channels');
  // ── Outputs ──
  T.setTab('outputs');
  let o2 = cardOf('CH2');
  change(field(o2, 'Name'), 'Elev,='); check(T.S.cur['out.1.name'] === 'Elev', 'output name cleaned');
  change(field(cardOf('CH2'), 'Reverse'), true); change(field(cardOf('CH2'), 'Lower limit %'), -120); change(field(cardOf('CH2'), 'Subtrim (0.1 %)'), 55);
  change(field(cardOf('CH2'), 'Curve'), -3); change(field(cardOf('CH2'), 'If the input is lost'), 1); change(field(cardOf('CH2'), 'Failsafe value %'), -80);
  check(T.S.cur['out.1'] === '1,-100,100,55,-3,1,-80', 'output: reverse, limit clamped, subtrim, !CV3, failsafe: ' + T.S.cur['out.1']);
  // ── Curves ──
  T.setTab('curves');
  let cv2 = cardOf('CV2');
  change(field(cv2, 'Points'), 3); check(T.S.cur['cv.1'] === '0,0,3,-100,0,100', 'resampled to 3 points');
  change(field(cardOf('CV2'), 'Point x'), 1); check(T.S.cur['cv.1'] === '1,0,3,-100,0,100,0', 'custom x with the middle at 0');
  cv2 = cardOf('CV2'); const xin = cv2.querySelectorAll('.xy')[1].querySelectorAll('input'); change(xin[0], 150);
  check(T.S.cur['cv.1'].endsWith(',99'), 'inner x clamped below the last point: ' + T.S.cur['cv.1']);
  change(field(cardOf('CV2'), 'Smooth'), true); change(field(cardOf('CV2'), 'Name'), 'thr curve');
  check(T.S.cur['cv.1'].startsWith('1,1,3') && T.S.cur['cv.1.name'] === 'thr cu', 'smooth, name 6 characters');
  check(cardOf('CV2').querySelector('svg polyline'), 'curve preview');
  // ── GVs ──
  T.setTab('gvars');
  const g2 = cardOf('GV2');
  change(field(g2, 'Minimum'), -50); change(field(cardOf('GV2'), 'Value'), -300);
  check(T.S.cur['gv.1'] === '-50,-50,1024,0,0', 'GV value kept within min..max: ' + T.S.cur['gv.1']);
  change(field(cardOf('GV2'), 'Name'), 'RATE'); check(T.opName(14, 1) === 'GV2 RATE', 'GV name shows in the source lists');
  // ── Trims and the radio's trim buttons ──
  T.setTab('trims');
  const t1 = cardOf('T1'); check(t1.textContent.includes('Aileron'), 'T1 owned by Aileron');
  change(field(t1, 'Up button'), 3); change(field(cardOf('T1'), 'Down button'), 0x41); change(field(cardOf('T1'), 'Value %'), 12); change(field(cardOf('T1'), 'Sounds at the ends / centre'), false);
  check(T.S.cur.tbtn.split(',')[0] === '3' && T.S.cur.tbtn.split(',')[8] === '65' && T.S.cur.trim.startsWith('12,') && T.S.cur.tso === '1', 'trim buttons (radio), value and sound (model)');
  // ── Controls ──
  T.setTab('controls');
  btn(main(), 'Add a control').click();
  check(T.S.cur['ctl.3'] === '1,0,0,CONTROL', 'a new control');
  const cc4 = cards().find(c => c.textContent.startsWith('CONTROL'));
  change(field(cc4, 'Kind'), 6); change(field(cards().find(c => c.textContent.startsWith('CONTROL')), 'Which'), 8);
  change(field(cards().find(c => c.textContent.startsWith('CONTROL')), 'Name'), 'Flaps');
  check(T.S.cur['ctl.3'] === '6,8,0,Flaps' && T.opName(6, 8) === 'Flaps (ADS A1)', 'panel pot ADS A1 named Flaps');
  btn(cards().find(c => c.textContent.startsWith('Arm')), 'Delete').click();
  check(T.S.cur['ctl.2'] === '0,0,0,', 'deleting a control sends an empty one');
  // ── Adjust GV ──
  T.setTab('sf');
  const row1 = () => cards().find(c => c.textContent.startsWith('Row 1'));
  change(field(row1(), 'Function'), 10);
  check(field(row1(), 'Global variable') && field(row1(), 'Value'), 'Adjust GV: GV and value');
  change(field(row1(), 'How'), 1); check(T.S.cur['sf.0'].split(',').slice(9, 13).join(',') === '1,330,12,0', 'follow a source: I1 by default: ' + T.S.cur['sf.0']);
  change(field(row1(), 'Source'), '13,1'); check(T.S.cur['sf.0'].endsWith(',13,1'), 'source T2');
  change(field(row1(), 'How'), 2); change(field(row1(), 'Step'), -5); check(T.S.cur['sf.0'].split(',')[8] === '-5', 'step −5');
  check([...field(row1(), 'Function').options].map(o => o.textContent).slice(9).join('|') === 'Say value|Adjust GV' && !main().textContent.includes('Dual rate'), 'no dual rate any more');
  // ── writing: live model → SET (+ PSAVE), changed keys only ──
  sent.length = 0; await T.writeChanges();
  check(sent.includes('SET ex.2=0,0,0,0,0,0,0,0,0,0,0') || !sent.some(t => t.startsWith('SET ex.2')), 'a removed input line is cleared');
  check(sent.includes('SET ctl.2=0,0,0,') && sent.includes('SET out.1=1,-100,100,55,-3,1,-80') && sent.includes('SET cv.1.name=thr cu'), 'changed keys written with SET');
  check(!sent.includes('SET cal.0=-32768,0,32767,0'), 'unchanged keys are not sent');
  check(sent.indexOf('APPLY') > 0 && sent.indexOf('PSAVE') > sent.indexOf('APPLY'), 'APPLY, then PSAVE into the active radio and model');
  check(Object.keys(T.S.cur).every(k => !/^ex\./.test(k) || T.S.cur[k] !== '0,0,0,0,0,0,0,0,0,0,0'), 'empty lines dropped after writing');
  // ── writing: a saved model → MBEGIN / MSET of every model key / MEND ──
  await T.editStored(T.S.lib.radios[0], T.S.lib.radios[0].models[0]);
  check(T.S.ctx.kind === 'stored' && T.S.ctx.mname === 'PLANE' && T.S.tab === 'inputs', 'editing the saved model');
  T.setTab('outputs'); change(field(cardOf('CH5'), 'Reverse'), true);
  sent.length = 0; await T.writeChanges();
  const mb = sent.indexOf('MBEGIN 0001 0002 PLANE'), me = sent.indexOf('MEND');
  check(mb >= 0 && me > mb && sent.includes('MSET out.4=1,-100,100,0,0,0,0') && sent.includes('MSET ex.0=0,1,0,100,0,1,0,0,0,0,1'), 'whole model uploaded, with the change');
  check(!sent.some(t => t.startsWith('RBEGIN')) && !sent.some(t => /^MSET (pio|ctl|cal|tbtn)/.test(t)) && !sent.some(t => t.startsWith('SET ')), 'radio untouched, nothing live');
  console.log(fails ? `${fails} FAILED` : 'ALL OK'); process.exit(fails ? 1 : 0);
})().catch(e => { console.log('ERR', e); process.exit(1); });
