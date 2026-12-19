// Extract a candidate AOB at a virtual address and count its occurrences in
// .text (must be exactly one for a hook target).
// node tools/sigcheck.js <libminecraftpe.so> <hexStartVaddr> <length>
const fs = require('fs');
const file = process.argv[2];
const startVaddr = parseInt(process.argv[3], 16);
const len = parseInt(process.argv[4], 10);
const fd = fs.openSync(file, 'r');

const eh = Buffer.alloc(64); fs.readSync(fd, eh, 0, 64, 0);
const shoff = Number(eh.readBigUInt64LE(0x28));
const shentsize = eh.readUInt16LE(0x3a);
const shnum = eh.readUInt16LE(0x3c);
const shstrndx = eh.readUInt16LE(0x3e);
const shRaw = Buffer.alloc(shentsize * shnum); fs.readSync(fd, shRaw, 0, shRaw.length, shoff);
const secs = [];
for (let i = 0; i < shnum; i++) {
  const o = i * shentsize;
  secs.push({
    nameOff: shRaw.readUInt32LE(o),
    addr: Number(shRaw.readBigUInt64LE(o + 16)),
    offset: Number(shRaw.readBigUInt64LE(o + 24)),
    size: Number(shRaw.readBigUInt64LE(o + 32)),
  });
}
const strSec = secs[shstrndx];
const strRaw = Buffer.alloc(strSec.size); fs.readSync(fd, strRaw, 0, strRaw.length, strSec.offset);
function cstr(b, o) { let e = o; while (b[e]) e++; return b.toString('utf8', o, e); }
for (const s of secs) s.name = cstr(strRaw, s.nameOff);
const text = secs.find(s => s.name === '.text');
if (!text) { console.error('no .text'); process.exit(1); }
function vaddrToOffset(vaddr) {
  for (const s of secs) {
    if ((s.offset || s.addr) && vaddr >= s.addr && vaddr < s.addr + s.size) return s.offset + (vaddr - s.addr);
  }
  return -1;
}

const at = vaddrToOffset(startVaddr);
if (at < 0) { console.error('start not mapped'); process.exit(1); }
const needle = Buffer.alloc(len); fs.readSync(fd, needle, 0, len, at);
console.log('sig:', [...needle].map(b => b.toString(16).padStart(2, '0')).join(' '));

const CH = 32 * 1024 * 1024;
const hits = [];
for (let pos = 0; pos < text.size; pos += CH) {
  const l = Math.min(CH + needle.length, text.size - pos);
  const b = Buffer.allocUnsafe(l); fs.readSync(fd, b, 0, l, text.offset + pos);
  let i = 0;
  while ((i = b.indexOf(needle, i)) !== -1) {
    hits.push('0x' + (text.addr + pos + i).toString(16));
    i += 1;
    if (hits.length > 5) break;
  }
  if (hits.length > 5) break;
}
console.log('hits:', hits.length, hits.slice(0, 5).join(' '));
fs.closeSync(fd);
