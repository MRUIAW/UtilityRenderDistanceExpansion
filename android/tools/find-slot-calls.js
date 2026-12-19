// Scan .text for `ldr xN, [xM, #0x838]` (Level vtable slot 263) and report.
const fs = require('fs');
const file = process.argv[2];
const fd = fs.openSync(file, 'r');
const eh = Buffer.alloc(64); fs.readSync(fd, eh, 0, 64, 0);
const shoff = Number(eh.readBigUInt64LE(0x28)), shentsize = eh.readUInt16LE(0x3a), shnum = eh.readUInt16LE(0x3c), shstrndx = eh.readUInt16LE(0x3e);
const shRaw = Buffer.alloc(shentsize * shnum); fs.readSync(fd, shRaw, 0, shRaw.length, shoff);
const secs = [];
for (let i = 0; i < shnum; i++) {
  const o = i * shentsize;
  secs.push({ nameOff: shRaw.readUInt32LE(o), addr: Number(shRaw.readBigUInt64LE(o + 16)), offset: Number(shRaw.readBigUInt64LE(o + 24)), size: Number(shRaw.readBigUInt64LE(o + 32)), type: shRaw.readUInt32LE(o + 4) });
}
const strSec = secs[shstrndx];
const strRaw = Buffer.alloc(strSec.size); fs.readSync(fd, strRaw, 0, strRaw.length, strSec.offset);
function cstr(b, o) { let e = o; while (b[e]) e++; return b.toString('utf8', o, e); }
for (const s of secs) s.name = cstr(strRaw, s.nameOff);
const text = secs.find(s => s.name === '.text');
const CH = 32 * 1024 * 1024;
const hits = [];
for (let start = 0; start < text.size; start += CH) {
  const len = Math.min(CH, text.size - start);
  const buf = Buffer.alloc(len); fs.readSync(fd, buf, 0, len, text.offset + start);
  for (let o = 0; o + 4 <= len; o += 4) {
    const insn = buf.readUInt32LE(o);
    if ((insn & 0xFFC00000) !== 0xF9400000) continue;
    const imm12 = (insn >> 10) & 0xFFF;
    if (imm12 !== 0x107) continue; // 0x838 / 8
    hits.push(text.addr + start + o);
  }
}
console.log('hits', hits.length);
for (const h of hits) console.log('0x' + h.toString(16));
fs.closeSync(fd);
