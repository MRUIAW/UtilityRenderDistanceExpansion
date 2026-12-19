// Dump 64-bit words at a virtual address: node tools/dump-vaddr.js <lib> <hexAddr> <count>
const fs = require('fs');
const file = process.argv[2];
const addr = parseInt(process.argv[3], 16);
const count = Number(process.argv[4] || 32);
const fd = fs.openSync(file, 'r');
const eh = Buffer.alloc(64); fs.readSync(fd, eh, 0, 64, 0);
const shoff = Number(eh.readBigUInt64LE(0x28));
const shentsize = eh.readUInt16LE(0x3a);
const shnum = eh.readUInt16LE(0x3c);
const shRaw = Buffer.alloc(shentsize * shnum); fs.readSync(fd, shRaw, 0, shRaw.length, shoff);
const secs = [];
for (let i = 0; i < shnum; i++) {
  const o = i * shentsize;
  secs.push({ flags: Number(shRaw.readBigUInt64LE(o + 8)), addr: Number(shRaw.readBigUInt64LE(o + 16)), offset: Number(shRaw.readBigUInt64LE(o + 24)), size: Number(shRaw.readBigUInt64LE(o + 32)) });
}
const alloc = secs.filter(s => s.flags & 2);
function toOff(v) { for (const s of alloc) if (v >= s.addr && v < s.addr + s.size) return s.offset + (v - s.addr); return -1; }
const off = toOff(addr);
const buf = Buffer.alloc(count * 8); fs.readSync(fd, buf, 0, buf.length, off);
for (let i = 0; i < count; i++) {
  const v = Number(buf.readBigUInt64LE(i * 8));
  console.log(`+0x${(i * 8).toString(16).padStart(3, '0')}  0x${v.toString(16).padStart(16, '0')}`);
}
fs.closeSync(fd);
