// Find BL/B instructions targeting one or more addresses.
// node tools/find-xrefs.js <lib> <hexTarget,...>
const fs = require('fs');
const file = process.argv[2];
const targets = process.argv[3].split(',').map(s => parseInt(s, 16));
const fd = fs.openSync(file, 'r');
const eh = Buffer.alloc(64); fs.readSync(fd, eh, 0, 64, 0);
const shoff = Number(eh.readBigUInt64LE(0x28)), shentsize = eh.readUInt16LE(0x3a), shnum = eh.readUInt16LE(0x3c), shstrndx = eh.readUInt16LE(0x3e);
const shRaw = Buffer.alloc(shentsize * shnum); fs.readSync(fd, shRaw, 0, shRaw.length, shoff);
const secs = [];
for (let i = 0; i < shnum; i++) {
  const o = i * shentsize;
  secs.push({ nameOff: shRaw.readUInt32LE(o), addr: Number(shRaw.readBigUInt64LE(o + 16)), offset: Number(shRaw.readBigUInt64LE(o + 24)), size: Number(shRaw.readBigUInt64LE(o + 32)) });
}
const strSec = secs[shstrndx];
const strRaw = Buffer.alloc(strSec.size); fs.readSync(fd, strRaw, 0, strRaw.length, strSec.offset);
function cstr(b, o) { let e = o; while (b[e]) e++; return b.toString('utf8', o, e); }
for (const s of secs) s.name = cstr(strRaw, s.nameOff);
const text = secs.find(s => s.name === '.text');
const CH = 32 * 1024 * 1024;
const targetSet = new Set(targets);
const hits = [];
for (let start = 0; start < text.size; start += CH) {
  const len = Math.min(CH, text.size - start);
  const buf = Buffer.alloc(len); fs.readSync(fd, buf, 0, len, text.offset + start);
  for (let o = 0; o + 4 <= len; o += 4) {
    const insn = buf.readUInt32LE(o);
    const op = insn >>> 26;
    if (op !== 0x25 && op !== 0x05) continue; // BL, B
    let imm = insn & 0x03FFFFFF;
    if (imm & 0x02000000) imm |= 0xFC000000; // sign extend
    const pc = text.addr + start + o;
    const dst = (pc + (imm << 2)) >>> 0;
    if (targetSet.has(dst)) hits.push({ from: pc, to: dst, kind: op === 0x25 ? 'bl' : 'b' });
  }
}
console.log('hits', hits.length);
for (const h of hits) console.log(`${h.kind} 0x${h.from.toString(16)} -> 0x${h.to.toString(16)}`);
fs.closeSync(fd);
