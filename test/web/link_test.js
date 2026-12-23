// Web editor: the connection (a simulated serial port and board, with the page's real link layer), unsaved changes, and the
// fields that change meaning with the kind of trigger / function.
let JSDOM; try { ({ JSDOM } = require('jsdom')); } catch (e) { ({ JSDOM } = require('/tmp/fontgen/node_modules/jsdom')); }
const fs = require('fs'), path = require('path');
let html = fs.readFileSync(path.join(__dirname, '../../web/AnyTxCompanion.html'), 'utf8');
html = html.replace(/renderAll\(\);\s*<\/script>/, 'renderAll();\nwindow.__t = { S, link, setTab, renderAll, writeChanges, editStored, readLive, readAfterConnect, withBusy, opName, unsaved };\n</script>');
const wait = ms => new Promise(r => setTimeout(r, ms));
let fails = 0; const check = (c, m) => { if (!c) { fails++; console.log('FAIL', m); } else console.log('ok  ', m); };
// ── the board: answers in lines; `delay[cmd]` ms late, `mute` = no answer at all ──
const gpio = [-1, -1, -1, 6, 7, 9, -1];                     // S3 pins
const board = { sent: [], delay: {}, mute: false, kv: {} };
for (const l of ['mode=0', 'out=0', 'usb=0', 'snd=1,20', 'mid=0', 'tso=0', 'pio=0', 'pout=0', 'trim=0,0,0,0,0,0,0,0,1', 'tbtn=' + Array(16).fill(255).join(',')]) { const i = l.indexOf('='); board.kv[l.slice(0, i)] = l.slice(i + 1); }
gpio.forEach((g, i) => { board.kv[`pin.${i}`] = `${g},0,0,100,2048,3995,0,${i >= 3 ? 1 : 0}`; });
for (let i = 0; i < 12; i++) board.kv[`sf.${i}`] = '0,0,0,0,1,1,0,0,0,0,330,0,30';
for (let i = 0; i < 6; i++) board.kv[`snd.tg.${i}`] = '0,0,0,1,0';
for (let i = 0; i < 16; i++) board.kv[`cal.${i}`] = '-32768,0,32767,0';
for (let i = 0; i < 4; i++) board.kv[`tm.${i}`] = '0,0,300,1';
board.kv['sf.5'] = '1,3,0,16384,1,1,0,0,0,0,330,0,30';      // a channel threshold in raw units, written by the old page
board.answer = c => {
  if (c === 'HELLO') return ['OK AnyTxCompanion 2'];
  if (c === 'GET') return [...Object.entries(board.kv).map(([k, v]) => `${k}=${v}`), 'OK'];
  if (c === 'RLIST') return ['R 0001 FFF0 0000 PAD', 'A 0001 0002', 'OK'];
  if (c === 'MLIST 0001') return ['M 0002 0 PLANE', 'OK'];
  if (c === 'RGET 0001') return ['name=PAD', 'dev=FFF0,0000', 'pio=0', 'OK'];
  if (c === 'MGET 0001 0002') return ['name=PLANE', 'mid=0', 'OK'];
  if (c.startsWith('SET ')) { const i = c.indexOf('='); board.kv[c.slice(4, i)] = c.slice(i + 1); }
  return ['OK'];
};
class Port extends EventTarget {
  constructor() { super(); this.isOpen = false; this.opens = 0; }
  async open() {
    if (this.isOpen) throw new Error('InvalidStateError: the port is already open');
    this.isOpen = true; this.opens++; let txt = '', chain = Promise.resolve(); const self = this;
    this.readable = new ReadableStream({ start(c) { self.ctl = c; } });
    this.writable = new WritableStream({ write(d) {
      txt += Buffer.from(d).toString(); let i;
      while ((i = txt.indexOf('\n')) >= 0) {
        const c = txt.slice(0, i).trim(); txt = txt.slice(i + 1); if (!c) continue;
        board.sent.push(c); if (board.mute) continue;
        const ms = board.delay[c] || 0; delete board.delay[c];
        chain = chain.then(async () => { if (ms) await wait(ms); try { self.ctl.enqueue(new TextEncoder().encode(board.answer(c).join('\n') + '\n')); } catch {} });
      }
    } });
  }
  async close() {
    if (this.readable.locked || this.writable.locked) throw new TypeError('cannot close a locked port');       // like the browser
    this.isOpen = false;
  }
}
const port = new Port(), serial = new EventTarget(); serial.requestPort = async () => port;
const asks = []; let answer = true;
const dom = new JSDOM(html, { runScripts: 'dangerously', pretendToBeVisual: true, beforeParse(win) {
  win.fetch = () => Promise.reject(new Error('no net')); win.scrollTo = () => {}; win.confirm = t => { asks.push(t); return answer; };
  win.TextEncoder = TextEncoder; win.TextDecoder = TextDecoder; win.navigator.serial = serial;
} });
const w = dom.window, T = w.__t, doc = w.document;
const main = () => doc.querySelector('#main'), row = n => [...main().querySelectorAll('.card')].find(c => c.querySelector('h3') && c.querySelector('h3').textContent.startsWith(n));
const field = (root, t) => { const l = [...root.querySelectorAll('label')].find(l => l.firstChild.textContent.startsWith(t)); return l && l.querySelector('select,input'); };
const change = (el, v) => { if (el.type === 'checkbox') el.checked = v; else el.value = String(v); el.dispatchEvent(new w.Event(el.type === 'range' ? 'input' : 'change')); };
const click = async () => { doc.querySelector('#bConnect').click(); for (let i = 0; i < 200 && doc.querySelector('#status').className.includes('wait'); i++) await wait(20); await wait(30); };
(async () => {
  check(main().textContent.includes('IO32') && main().textContent.includes('IO17'), 'connection hint names the pins of both boards');
  await click();
  check(T.link.ready && T.S.ctx.kind === 'live' && T.S.lib.radios.length === 1, 'connected over the serial port');
  // ── disconnect closes the port, so it can be opened again ──
  await click(); check(!T.link.ready && !port.isOpen, 'Disconnect closes the port');
  await click(); check(T.link.ready && port.opens === 2, 'connecting again works');
  // ── a late answer is not taken for the answer of the next command ──
  board.delay['PING'] = 300; const p = await T.link.cmd('PING', 100, true);
  const g = await T.link.cmd('RLIST', 3000, true);
  check(!p.ok && p.msg === 'timeout' && g.ok && g.lines.length === 2, 'after a timeout the next command gets its own answer');
  // ── triggers ──
  T.setTab('sf');
  check(T.S.cur['sf.5'].split(',')[3] === '50' && field(row('Row 6'), 'Threshold').value === '50', 'old raw channel threshold becomes 50 %');
  change(field(row('Row 1'), 'Function'), 1); change(field(row('Row 1'), 'Trigger source'), 3);
  change(field(row('Row 1'), 'Threshold'), 40); check(T.S.cur['sf.0'].split(',')[3] === '40', 'channel threshold is written in %');
  change(field(row('Row 1'), 'Trigger source'), 1); change(field(row('Row 1'), 'Threshold'), 40); check(T.S.cur['sf.0'].split(',')[3] === '13107', 'stick threshold is written in raw units');
  change(field(row('Row 1'), 'Trigger source'), 2); change(field(row('Row 1'), 'Button'), 24); change(field(row('Row 1'), 'Trigger source'), 8);
  check(T.S.cur['sf.0'].split(',')[2] === '0' && field(row('Row 1'), 'Logic switch').value === '0', 'a new trigger kind starts from its first item');
  change(field(row('Row 1'), 'Trigger source'), 7);
  const pins = [...field(row('Row 1'), 'Panel pin').options].map(o => o.textContent);
  check(pins.length === 17 && pins[0].startsWith('IO6') && T.S.cur['sf.0'].split(',')[2] === '3', 'only the pins of this board are offered: ' + pins.slice(0, 4).join(', '));
  change(field(row('Row 1'), 'Function'), 9); check(T.S.cur['sf.0'].split(',')[6] === '1' && T.S.cur['sf.0'].split(',')[10] === '0', 'Say value starts with Battery, once');
  change(field(row('Row 1'), 'Say sensor'), 17); change(field(row('Row 1'), 'Function'), 1);
  check(T.S.cur['sf.0'].split(',')[6] === '0' && field(row('Row 1'), 'Override channel').value === '0', 'the sensor number does not turn into a channel');
  T.setTab('sound'); change(field(row('Sound trigger 1'), 'Source'), 2); change(field(row('Sound trigger 1'), 'Button'), 30); change(field(row('Sound trigger 1'), 'Source'), 6);
  check(T.S.cur['snd.tg.0'].startsWith('6,3,') && field(row('Sound trigger 1'), 'Panel pot').value === '3', 'sound trigger: the same');
  T.setTab('model'); change(field(main(), 'Model ID'), '3.6'); check(T.S.cur.mid === '4', 'only whole numbers are written');
  // ── editing while the changes are being written ──
  board.delay['APPLY'] = 150; const wr = T.writeChanges(); await wait(60); T.S.cur['snd'] = '1,25';
  const second = T.withBusy('', async () => { throw new Error('must not run'); }); await second; await wr;
  check(T.S.base.snd === '1,20' && T.unsaved() === 1, 'a change made during writing stays unsaved');
  // ── unsaved changes ──
  answer = false; asks.length = 0; await T.editStored(T.S.lib.radios[0], T.S.lib.radios[0].models[0]);
  check(asks.length === 1 && T.S.ctx.kind === 'live' && T.S.cur.snd === '1,25', 'asks before dropping unsaved changes');
  answer = true; await T.editStored(T.S.lib.radios[0], T.S.lib.radios[0].models[0]);
  check(T.S.ctx.kind === 'stored' && T.S.cur.snd === '1,20', 'dropped settings show the board’s value again');
  T.S.cur.mid = '9'; port.ctl.error(new Error('device lost')); await wait(50);
  check(!T.link.ready && !port.isOpen, 'unplugged adapter: disconnected, port released');
  asks.length = 0; await click();
  check(T.link.ready && asks.length === 1 && T.S.ctx.kind === 'stored' && T.S.cur.mid === '9' && T.unsaved() === 1, 'after connecting again the unwritten change can be kept');
  // ── a board that went silent ──
  board.mute = true; const t0 = Date.now(); const q = T.link.cmd('GET', 200, true), q2 = T.link.cmd('PING', 200, true); await q; const r2 = await q2;
  check(!r2.ok && !T.link.ready && !port.isOpen && Date.now() - t0 < 9000, 'silent board: disconnected instead of looking connected');
  console.log(fails ? `${fails} FAILED` : 'ALL OK'); process.exit(fails ? 1 : 0);
})().catch(e => { console.log('ERR', e); process.exit(1); });
