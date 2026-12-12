// minimal ECMA-335 reader: node cil.js <dll> types [regex] | members <TypeFullName> | il <Type> <method>
const fs = require('fs');
const B = fs.readFileSync(process.argv[2]);
const u16 = o => B.readUInt16LE(o), u32 = o => B.readUInt32LE(o);
// PE -> CLI header
const pe = u32(0x3c), nsec = u16(pe + 6), opt = pe + 24, magic = u16(opt);
const dd = opt + (magic === 0x20b ? 112 : 96);
const secs = [];
for (let i = 0, s = opt + u16(pe + 20); i < nsec; i++, s += 40) secs.push({ va: u32(s + 12), sz: u32(s + 8), raw: u32(s + 20) });
const rva = r => { for (const s of secs) if (r >= s.va && r < s.va + Math.max(s.sz, 1)) return r - s.va + s.raw; throw 'rva ' + r; };
const cli = rva(u32(dd + 14 * 8));
const md = rva(u32(cli + 8));
const vlen = u32(md + 12);
let p = md + 16 + vlen + 2;
const nstreams = u16(p); p += 2;
const st = {};
for (let i = 0; i < nstreams; i++) {
  const off = u32(p), size = u32(p + 4); p += 8;
  let n = ''; while (B[p]) n += String.fromCharCode(B[p++]); p = (p + 4) & ~3;
  st[n] = { o: md + off, size };
}
const T = st['#~'] || st['#-'];
const hs = B[T.o + 6], valid = B.readBigUInt64LE(T.o + 8);
const rows = []; let q = T.o + 24;
for (let i = 0; i < 64; i++) if (valid >> BigInt(i) & 1n) { rows[i] = u32(q); q += 4; } else rows[i] = 0;
const strI = hs & 1 ? 4 : 2, guidI = hs & 2 ? 4 : 2, blobI = hs & 4 ? 4 : 2;
const idx = t => rows[t] > 0xffff ? 4 : 2;
const coded = (bits, ts) => Math.max(...ts.map(t => rows[t] || 0)) < (1 << (16 - bits)) ? 2 : 4;
const TDOR = coded(2, [2, 1, 27]), RS = coded(2, [0, 26, 35, 1]), MRP = coded(3, [2, 1, 26, 6, 27]),
  HC = coded(2, [4, 8, 23]), HCA = coded(5, [6, 4, 1, 2, 8, 9, 10, 0, 14, 23, 20, 17, 26, 27, 32, 35, 38, 39, 40, 42, 44, 43]),
  HFM = coded(1, [4, 8]), HS = coded(2, [6, 2, 3 ]), MDOR = coded(1, [6, 10]), HSem = coded(1, [20, 23]), IMF = coded(1, [4, 6]), Impl = coded(2, [38, 35, 39]), TOMD = coded(1, [2, 6]);
const S = strI, G = guidI, Bl = blobI;
const schema = {
  0: [2, S, G, G, G], 1: [RS, S, S], 2: [4, S, S, TDOR, idx(4), idx(6)], 3: [idx(4)], 4: [2, S, Bl], 5: [idx(6)],
  6: [4, 2, 2, S, Bl, idx(8)], 7: [idx(8)], 8: [2, 2, S], 9: [idx(2), TDOR], 10: [MRP, S, Bl], 11: [2, HC, Bl],
  12: [HCA, coded(3, [6, 10]), Bl], 13: [HFM, Bl], 14: [2, HS, Bl], 15: [2, 4, idx(2)], 16: [4, idx(4)], 17: [Bl],
  18: [idx(2), idx(20)], 19: [idx(20)], 20: [2, S, TDOR], 21: [idx(2), idx(23)], 22: [idx(23)], 23: [2, S, Bl],
  24: [2, idx(6), HSem], 25: [idx(2), MDOR, MDOR], 26: [S], 27: [Bl], 28: [2, MDOR, S, idx(26)], 29: [4, idx(4)],
  32: [4, 2, 2, 2, 2, 4, Bl, S, S], 33: [4], 34: [4, 4, 4], 35: [2, 2, 2, 2, 4, Bl, S, S, Bl], 36: [4, idx(35)],
  37: [4, 4, 4, idx(35)], 38: [4, S, Bl], 39: [4, 4, S, S, Impl], 40: [idx(2), idx(2)], 41: [], 42: [2, 2, TOMD, S],
  43: [MDOR, Bl], 44: [idx(42), TDOR],
};
const tab = {};
for (let t = 0; t < 64; t++) {
  if (!rows[t]) continue;
  const sc = schema[t]; const w = sc.reduce((a, b) => a + b, 0);
  tab[t] = { o: q, w, sc }; q += w * rows[t];
}
const rd = (o, n) => n === 2 ? u16(o) : u32(o);
const row = (t, i) => { const { o, w, sc } = tab[t]; let x = o + (i - 1) * w; return sc.map(n => { const v = rd(x, n); x += n; return v; }); };
const str = i => { let o = st['#Strings'].o + i, s = ''; while (B[o]) s += String.fromCharCode(B[o++]); return Buffer.from(s, 'latin1').toString('utf8'); };
const us = i => { let o = st['#US'].o + i; let len = B[o]; if ((len & 0x80) === 0) o += 1; else if ((len & 0xc0) === 0x80) { len = ((len & 0x3f) << 8) | B[o + 1]; o += 2; } else { len = ((len & 0x1f) << 24) | (B[o + 1] << 16) | (B[o + 2] << 8) | B[o + 3]; o += 4; } return B.toString('utf16le', o, o + len - 1); };
const nT = rows[2];
const types = [];
const nested = {}; if (rows[41]) for (let i = 1; i <= rows[41]; i++) { const [n, e] = row(41, i); nested[n] = e; }
for (let i = 1; i <= nT; i++) { const r = row(2, i); types.push({ i, flags: r[0], name: str(r[1]), ns: str(r[2]), ext: r[3], f: r[4], m: r[5] }); }
const fullname = i => { const t = types[i - 1]; return (nested[i] ? fullname(nested[i]) + '/' : (t.ns ? t.ns + '.' : '')) + t.name; };
const range = (i, k, tbl) => { const s = types[i - 1][k]; const e = i < nT ? types[i][k] : rows[tbl] + 1; return [s, e]; };
const methodOwner = mi => { let lo = 0, hi = nT - 1; while (lo < hi) { const mid = (lo + hi + 1) >> 1; if (types[mid].m <= mi) lo = mid; else hi = mid - 1; } return lo + 1; };
const trefName = i => { const r = row(1, i); return (str(r[2]) ? str(r[2]) + '.' : '') + str(r[1]); };
const tdorName = c => { const t = c & 3, i = c >> 2; return t === 0 ? fullname(i) : t === 1 ? trefName(i) : 'spec#' + i; };
const tokName = tok => { try { return tokName0(tok); } catch (e) { return "tok" + tok.toString(16); } };
const tokName0 = tok => {
  const t = tok >>> 24, i = tok & 0xffffff;
  if (t === 6) { const r = row(6, i); return fullname(methodOwner(i)) + '::' + str(r[3]); }
  if (t === 10) { const r = row(10, i); const c = r[0], ct = c & 7, ci = c >> 3; const own = ct === 1 ? trefName(ci) : ct === 0 ? fullname(ci) : ct === 3 ? fullname(methodOwner(ci)) : ct === 4 ? 'spec#' + ci : '?'; return own + '::' + str(r[1]); }
  if (t === 4) { const r = row(4, i); let o = 1; for (const ty of types) if (ty.f <= i) o = ty.i; return fullname(o) + '::' + str(r[1]); }
  if (t === 43) { const r = row(43, i); return tokName(((r[0] & 1) ? 10 : 6) << 24 | (r[0] >> 1)) + '<>'; }
  if (t === 1) return trefName(i); if (t === 2) return fullname(i); if (t === 27) return 'spec#' + i;
  return 'tok' + tok.toString(16);
};
const cmd = process.argv[3];
if (cmd === 'types') { const re = new RegExp(process.argv[4] || '.'); for (let i = 1; i <= nT; i++) { const n = fullname(i); if (re.test(n)) console.log(n + ' : ' + tdorName(types[i - 1].ext)); } }
const findType = n => { for (let i = 1; i <= nT; i++) if (fullname(i) === n) return i; throw 'no type ' + n; };
if (cmd === 'members') {
  const ti = findType(process.argv[4]);
  console.log('extends', tdorName(types[ti - 1].ext));
  const [fs0, fe] = range(ti, 'f', 4); for (let f = fs0; f < fe; f++) { const r = row(4, f); console.log('  F', (r[0] & 0x10) ? 'static' : '', str(r[1])); }
  const [ms, me] = range(ti, 'm', 6); for (let m = ms; m < me; m++) { const r = row(6, m); console.log('  M', (r[2] & 0x10) ? 'static' : '', str(r[3]), 'rva', r[0] ? 1 : 0); }
}
// IL
const OP = {}; const def = (c, n, a) => OP[c] = [n, a];
[[0, 'nop'], [1, 'break'], [2, 'ldarg.0'], [3, 'ldarg.1'], [4, 'ldarg.2'], [5, 'ldarg.3'], [6, 'ldloc.0'], [7, 'ldloc.1'], [8, 'ldloc.2'], [9, 'ldloc.3'], [10, 'stloc.0'], [11, 'stloc.1'], [12, 'stloc.2'], [13, 'stloc.3'], [0x14, 'ldnull'], [0x15, 'ldc.i4.m1'], [0x25, 'dup'], [0x26, 'pop'], [0x2a, 'ret']].forEach(([c, n]) => def(c, n, 0));
for (let c = 0x16; c <= 0x1e; c++) def(c, 'ldc.i4.' + (c - 0x16), 0);
[[0x0e, 'ldarg.s'], [0x0f, 'ldarga.s'], [0x10, 'starg.s'], [0x11, 'ldloc.s'], [0x12, 'ldloca.s'], [0x13, 'stloc.s'], [0x1f, 'ldc.i4.s']].forEach(([c, n]) => def(c, n, 1));
def(0x20, 'ldc.i4', 4); def(0x21, 'ldc.i8', 8); def(0x22, 'ldc.r4', 'r4'); def(0x23, 'ldc.r8', 8);
def(0x27, 'jmp', 't'); def(0x28, 'call', 't'); def(0x29, 'calli', 4);
for (let c = 0x2b; c <= 0x37; c++) def(c, 'br.s#' + c.toString(16), 1);
for (let c = 0x38; c <= 0x44; c++) def(c, 'br#' + c.toString(16), 4);
def(0x45, 'switch', 'sw');
for (let c = 0x46; c <= 0x6e; c++) def(c, 'op' + c.toString(16), 0);
def(0x6f, 'callvirt', 't'); def(0x70, 'cpobj', 't'); def(0x71, 'ldobj', 't'); def(0x72, 'ldstr', 's'); def(0x73, 'newobj', 't'); def(0x74, 'castclass', 't'); def(0x75, 'isinst', 't'); def(0x76, 'conv.r.un', 0); def(0x79, 'unbox', 't'); def(0x7a, 'throw', 0);
def(0x7b, 'ldfld', 't'); def(0x7c, 'ldflda', 't'); def(0x7d, 'stfld', 't'); def(0x7e, 'ldsfld', 't'); def(0x7f, 'ldsflda', 't'); def(0x80, 'stsfld', 't'); def(0x81, 'stobj', 't');
for (let c = 0x82; c <= 0x8b; c++) def(c, 'conv' + c.toString(16), 0);
def(0x8c, 'box', 't'); def(0x8d, 'newarr', 't'); def(0x8e, 'ldlen', 0); def(0x8f, 'ldelema', 't');
for (let c = 0x90; c <= 0xa2; c++) def(c, 'elem' + c.toString(16), 0);
def(0xa3, 'ldelem', 't'); def(0xa4, 'stelem', 't'); def(0xa5, 'unbox.any', 't');
for (let c = 0xb3; c <= 0xba; c++) def(c, 'conv' + c.toString(16), 0);
def(0xc2, 'refanyval', 't'); def(0xc3, 'ckfinite', 0); def(0xc6, 'mkrefany', 't'); def(0xd0, 'ldtoken', 't');
for (let c = 0xd1; c <= 0xdc; c++) def(c, 'op' + c.toString(16), 0);
def(0xdd, 'leave', 4); def(0xde, 'leave.s', 1); def(0xdf, 'stind.i', 0); def(0xe0, 'conv.u', 0);
const OP2 = { 0x00: ['arglist', 0], 0x01: ['ceq', 0], 0x02: ['cgt', 0], 0x03: ['cgt.un', 0], 0x04: ['clt', 0], 0x05: ['clt.un', 0], 0x06: ['ldftn', 't'], 0x07: ['ldvirtftn', 't'], 0x09: ['ldarg', 2], 0x0a: ['ldarga', 2], 0x0b: ['starg', 2], 0x0c: ['ldloc', 2], 0x0d: ['ldloca', 2], 0x0e: ['stloc', 2], 0x0f: ['localloc', 0], 0x11: ['endfilter', 0], 0x12: ['unaligned', 1], 0x13: ['volatile', 0], 0x14: ['tail', 0], 0x15: ['initobj', 't'], 0x16: ['constrained', 't'], 0x17: ['cpblk', 0], 0x18: ['initblk', 0], 0x1a: ['rethrow', 0], 0x1c: ['sizeof', 't'], 0x1d: ['refanytype', 0], 0x1e: ['readonly', 0] };
function il(mi) {
  const r = row(6, mi); if (!r[0]) return ['(no body)'];
  let o = rva(r[0]); let size;
  if ((B[o] & 3) === 2) { size = B[o] >> 2; o += 1; } else { size = u32(o + 4); o += (B[o + 1] >> 4) * 4; }
  const out = []; const end = o + size; const base = o;
  while (o < end) {
    const at = o - base; let c = B[o++], d;
    if (c === 0xfe) { d = OP2[B[o++]] || ['fe?', 0]; } else d = OP[c] || ['?' + c.toString(16), 0];
    let [n, a] = d, s = n;
    if (a === 1) { s += ' ' + B.readInt8(o); o += 1; } else if (a === 2) { s += ' ' + u16(o); o += 2; }
    else if (a === 4) { s += ' ' + B.readInt32LE(o); o += 4; } else if (a === 8) { o += 8; }
    else if (a === 'r4') { s += ' ' + B.readFloatLE(o); o += 4; }
    else if (a === 't') { s += ' ' + tokName(u32(o)); o += 4; }
    else if (a === 's') { s += ' "' + us(u32(o) & 0xffffff) + '"'; o += 4; }
    else if (a === 'sw') { const k = u32(o); o += 4 + 4 * k; s += ' [' + k + ']'; }
    out.push(at.toString().padStart(4) + ': ' + s);
  }
  return out;
}
if (cmd === 'il') {
  const ti = findType(process.argv[4]); const [ms, me] = range(ti, 'm', 6);
  for (let m = ms; m < me; m++) if (str(row(6, m)[3]) === process.argv[5] || process.argv[5] === '*') { console.log('== ' + str(row(6, m)[3])); console.log(il(m).join('\n')); }
}
if (cmd === 'calls') { // who calls <regex target>
  const re = new RegExp(process.argv[4]);
  for (let ti = 1; ti <= nT; ti++) { const [ms, me] = range(ti, 'm', 6); for (let m = ms; m < me; m++) { const lines = il(m).filter(l => /call|newobj|ldftn|ldstr/.test(l) && re.test(l)); if (lines.length) console.log(fullname(ti) + '::' + str(row(6, m)[3]) + ' -> ' + lines.map(l => l.split(': ')[1]).join(' | ')); } }
}
