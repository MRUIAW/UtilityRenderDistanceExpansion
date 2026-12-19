// List every vtable that references a typeinfo (primary and secondary).
// Usage: node tools/vtables-all.js <lib> <typeinfo> [slots]
const fs = require('fs');
const file = process.argv[2];
const type = process.argv[3];
const slotCount = Number(process.argv[4] || 18);
if (!file || !type) { console.error('usage: node vtables-all.js <lib> <typeinfo> [slots]'); process.exit(1); }

const fd = fs.openSync(file, 'r');
const size = fs.fstatSync(fd).size;
function readAt(offset, length) { const b = Buffer.allocUnsafe(length); fs.readSync(fd, b, 0, length, offset); return b; }
const eh = readAt(0, 64);
const shoff = Number(eh.readBigUInt64LE(0x28));
const shentsize = eh.readUInt16LE(0x3a);
const shnum = eh.readUInt16LE(0x3c);
const shstrndx = eh.readUInt16LE(0x3e);
const shRaw = readAt(shoff, shentsize * shnum);
const sections = [];
for (let i = 0; i < shnum; i++) {
  const o = i * shentsize;
  sections.push({
    nameOff: shRaw.readUInt32LE(o), flags: Number(shRaw.readBigUInt64LE(o + 8)),
    addr: Number(shRaw.readBigUInt64LE(o + 16)), offset: Number(shRaw.readBigUInt64LE(o + 24)),
    size: Number(shRaw.readBigUInt64LE(o + 32)), type: shRaw.readUInt32LE(o + 4),
  });
}
const str = sections[shstrndx];
const strRaw = readAt(str.offset, str.size);
function cstr(buf, off) { let e = off; while (buf[e]) e++; return buf.toString('utf8', off, e); }
for (const s of sections) s.name = cstr(strRaw, s.nameOff);
const alloc = sections.filter(s => (s.flags & 2) && s.type !== 8);
function toOff(v) { for (const s of alloc) if (v >= s.addr && v < s.addr + s.size) return s.offset + (v - s.addr); return -1; }
const reloc = new Map();
const rela = sections.find(s => s.name === '.rela.dyn');
if (rela) {
  const raw = readAt(rela.offset, rela.size);
  for (let o = 0; o + 24 <= raw.length; o += 24) {
    const off = Number(raw.readBigUInt64LE(o));
    const info = Number(raw.readBigUInt64LE(o + 8));
    const add = Number(raw.readBigUInt64LE(o + 16));
    if ((info & 0xffffffff) === 1027) reloc.set(off, add);
  }
}
function u64(v) { if (reloc.has(v)) return reloc.get(v); const o = toOff(v); return o < 0 ? 0 : Number(readAt(o, 8).readBigUInt64LE(0)); }
function findString(name) {
  const needle = Buffer.from(name + '\0');
  for (const s of alloc) {
    if (s.type === 8) continue;
    const chunk = 32 * 1024 * 1024;
    for (let start = 0; start < s.size; start += chunk) {
      const len = Math.min(chunk + needle.length, s.size - start);
      const buf = readAt(s.offset + start, len);
      const idx = buf.indexOf(needle);
      if (idx >= 0) return s.addr + start + idx;
    }
  }
  return 0;
}
const strAddr = findString(type);
if (!strAddr) { console.log('string not found'); process.exit(1); }
const relro = sections.find(s => s.name === '.data.rel.ro');
const buf = readAt(relro.offset, relro.size);
let typeInfo = 0;
for (let o = 8; o + 8 <= buf.length; o += 8) {
  const target = relro.addr + o;
  const v = reloc.has(target) ? reloc.get(target) : Number(buf.readBigUInt64LE(o));
  if (v === strAddr) { typeInfo = target - 8; break; }
}
console.log('typeinfo=0x' + typeInfo.toString(16), 'nameStr=0x' + strAddr.toString(16));
const text = sections.find(s => s.name === '.text');
for (let o = 8; o + 8 <= buf.length; o += 8) {
  const target = relro.addr + o;
  const v = reloc.has(target) ? reloc.get(target) : Number(buf.readBigUInt64LE(o));
  if (v !== typeInfo) continue;
  const offToTop = u64(target - 8);
  if (offToTop > 0x100000 || offToTop < -0x100000) continue;
  const vtable = target + 8;
  const first = u64(vtable);
  if (!(first >= text.addr && first < text.addr + text.size)) continue;
  const slots = [];
  for (let i = 0; i < slotCount; i++) {
    const fn = u64(vtable + i * 8);
    slots.push('0x' + fn.toString(16) + (fn >= text.addr && fn < text.addr + text.size ? '' : '!'));
  }
  console.log(`vtable=0x${vtable.toString(16)} offsetToTop=${offToTop}`);
  console.log('  ' + slots.join(' '));
}
fs.closeSync(fd);
