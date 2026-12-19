// Print selected vtable slots for a RTTI type.
// node tools/get-slot.js <lib> <typeinfo> <slot,slot,...>
const fs = require('fs');
const file = process.argv[2], type = process.argv[3];
const wanted = (process.argv[4] || '').split(',').filter(Boolean).map(Number);

const fd = fs.openSync(file, 'r');
const eh = Buffer.alloc(64); fs.readSync(fd, eh, 0, 64, 0);
const shoff = Number(eh.readBigUInt64LE(0x28));
const shentsize = eh.readUInt16LE(0x3a), shnum = eh.readUInt16LE(0x3c), shstrndx = eh.readUInt16LE(0x3e);
const shRaw = Buffer.alloc(shentsize * shnum); fs.readSync(fd, shRaw, 0, shRaw.length, shoff);
const secs = [];
for (let i = 0; i < shnum; i++) {
  const o = i * shentsize;
  secs.push({
    nameOff: shRaw.readUInt32LE(o),
    flags: Number(shRaw.readBigUInt64LE(o + 8)),
    addr: Number(shRaw.readBigUInt64LE(o + 16)),
    offset: Number(shRaw.readBigUInt64LE(o + 24)),
    size: Number(shRaw.readBigUInt64LE(o + 32)),
    type: shRaw.readUInt32LE(o + 4),
  });
}
const strSec = secs[shstrndx];
const strRaw = Buffer.alloc(strSec.size); fs.readSync(fd, strRaw, 0, strRaw.length, strSec.offset);
function cstr(b, o) { let e = o; while (b[e]) e++; return b.toString('utf8', o, e); }
for (const s of secs) s.name = cstr(strRaw, s.nameOff);

const alloc = secs.filter(s => (s.flags & 2) && s.type !== 8);
function toOff(v) { for (const s of alloc) if (v >= s.addr && v < s.addr + s.size) return s.offset + (v - s.addr); return -1; }

const reloc = new Map();
const rela = secs.find(s => s.name === '.rela.dyn');
if (rela) {
  const raw = Buffer.alloc(rela.size);
  fs.readSync(fd, raw, 0, raw.length, rela.offset);
  for (let o = 0; o + 24 <= raw.length; o += 24) {
    const off = Number(raw.readBigUInt64LE(o));
    const info = Number(raw.readBigUInt64LE(o + 8));
    const add = Number(raw.readBigUInt64LE(o + 16));
    if ((info & 0xffffffff) === 1027) reloc.set(off, add);
  }
}
console.error('relocations', reloc.size);

function u64(v) {
  if (reloc.has(v)) return reloc.get(v);
  const o = toOff(v);
  if (o < 0) return 0;
  const b = Buffer.alloc(8);
  fs.readSync(fd, b, 0, 8, o);
  return Number(b.readBigUInt64LE(0));
}
function findString(name) {
  const needle = Buffer.from(name + '\0');
  for (const s of alloc) {
    if (s.type === 8) continue;
    const chunk = 32 * 1024 * 1024;
    for (let start = 0; start < s.size; start += chunk) {
      const len = Math.min(chunk + needle.length, s.size - start);
      const b = Buffer.alloc(len);
      fs.readSync(fd, b, 0, len, s.offset + start);
      const idx = b.indexOf(needle);
      if (idx >= 0) return s.addr + start + idx;
    }
  }
  return 0;
}

const strAddr = findString(type);
const relro = secs.find(s => s.name === '.data.rel.ro');
const buf = Buffer.alloc(relro.size);
fs.readSync(fd, buf, 0, buf.length, relro.offset);

let typeInfo = 0;
for (let o = 8; o + 8 <= buf.length; o += 8) {
  const target = relro.addr + o;
  const v = reloc.has(target) ? reloc.get(target) : Number(buf.readBigUInt64LE(o));
  if (v === strAddr && strAddr !== 0) { typeInfo = target - 8; break; }
}
let vtable = 0;
for (let o = 8; o + 8 <= buf.length; o += 8) {
  const target = relro.addr + o;
  const v = reloc.has(target) ? reloc.get(target) : Number(buf.readBigUInt64LE(o));
  if (v !== typeInfo || !typeInfo) continue;
  if (u64(target - 8) !== 0) continue;
  vtable = target + 8;
  break;
}
console.log('str=0x' + strAddr.toString(16), 'typeinfo=0x' + typeInfo.toString(16), 'vtable=0x' + vtable.toString(16));
for (const slot of wanted) console.log(`slot ${slot}: 0x${u64(vtable + slot * 8).toString(16)}`);
fs.closeSync(fd);
