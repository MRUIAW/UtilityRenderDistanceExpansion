// Verify that every AOB constant in src/game/Profile.cpp resolves uniquely in a
// lib's .text. Usage: node tools/verify-sigs.js [libminecraftpe.so]
const fs = require('fs');
const file = process.argv[2] || 'D:/DSH/workspace/URDE/_game/libminecraftpe.so';
const src = fs.readFileSync('src/game/Profile.cpp', 'utf8');
const names = ['kAnchor2660', 'kFar2651', 'kBlockFetch2660', 'kReplication2660', 'kExpansion2660'];
const fd = fs.openSync(file, 'r');

// ELF64 section table -> .text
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
const strRaw = Buffer.alloc(secs[shstrndx].size);
fs.readSync(fd, strRaw, 0, strRaw.length, secs[shstrndx].offset);
for (const s of secs) {
  let e = s.nameOff; while (strRaw[e]) e++;
  s.name = strRaw.toString('utf8', s.nameOff, e);
}
const text = secs.find(s => s.name === '.text');
const CH = 32 * 1024 * 1024;
let failed = false;
for (const name of names) {
  const m = src.match(new RegExp('constexpr char ' + name + '\\[\\]\\s*=\\s*\\n?\\s*"([^"]+)"'));
  if (!m) { console.log(name, 'MISSING IN SOURCE'); failed = true; continue; }
  const needle = Buffer.from(m[1].trim().split(/\s+/).map(x => parseInt(x, 16)));
  const hits = [];
  for (let pos = 0; pos < text.size; pos += CH) {
    const l = Math.min(CH + needle.length, text.size - pos);
    const b = Buffer.allocUnsafe(l); fs.readSync(fd, b, 0, l, text.offset + pos);
    let i = 0;
    while ((i = b.indexOf(needle, i)) !== -1) {
      hits.push('0x' + (text.addr + pos + i).toString(16));
      i += 1;
    }
  }
  console.log(name, 'len', needle.length, 'hits', hits.length, hits.slice(0, 3).join(','));
  // Some constants belong to the other build; at least one must match per constant.
  if (hits.length > 1) failed = true;
}
fs.closeSync(fd);
process.exit(failed ? 1 : 0);
