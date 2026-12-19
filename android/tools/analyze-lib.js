// Minimal ELF64 (AArch64) reader + vtable/RTTI locator for libminecraftpe.so.
// Usage: node tools/analyze-lib.js <libminecraftpe.so> [typeinfo...]
const fs = require('fs');

const file = process.argv[2];
const types = process.argv.slice(3);
if (!file) { console.error('usage: node analyze-lib.js <lib> [typeinfo...]'); process.exit(1); }

const fd = fs.openSync(file, 'r');
const size = fs.fstatSync(fd).size;

function readAt(offset, length) {
  const buf = Buffer.allocUnsafe(length);
  fs.readSync(fd, buf, 0, length, offset);
  return buf;
}
function u16(b, o) { return b.readUInt16LE(o); }
function u32(b, o) { return b.readUInt32LE(o); }
function u64(b, o) { return Number(b.readBigUInt64LE(o)); }

const eh = readAt(0, 64);
const shoff = u64(eh, 0x28);
const shentsize = u16(eh, 0x3a);
const shnum = u16(eh, 0x3c);
const shstrndx = u16(eh, 0x3e);

const shRaw = readAt(shoff, shentsize * shnum);
const sections = [];
for (let i = 0; i < shnum; i++) {
  const o = i * shentsize;
  sections.push({
    index: i,
    nameOff: u32(shRaw, o),
    type: u32(shRaw, o + 4),
    flags: u64(shRaw, o + 8),
    addr: u64(shRaw, o + 16),
    offset: u64(shRaw, o + 24),
    size: u64(shRaw, o + 32),
    link: u32(shRaw, o + 40),
    entsize: u64(shRaw, o + 56),
  });
}
const strtab = sections[shstrndx];
const strRaw = readAt(strtab.offset, strtab.size);
function cstr(buf, off) { let e = off; while (buf[e] !== 0) e++; return buf.toString('utf8', off, e); }
for (const s of sections) s.name = cstr(strRaw, s.nameOff);

const allocSections = sections.filter(s => s.flags & 2 && s.type !== 8);
function sectionAtVaddr(vaddr) {
  for (const s of allocSections) if (vaddr >= s.addr && vaddr < s.addr + s.size) return s;
  return null;
}
function vaddrToOffset(vaddr) {
  const s = sectionAtVaddr(vaddr);
  return s ? s.offset + (vaddr - s.addr) : -1;
}

// Apply R_AARCH64_RELATIVE relocations lazily: map target vaddr -> addend.
const reloc = new Map();
const rela = sections.find(s => s.name === '.rela.dyn');
if (rela) {
  const raw = readAt(rela.offset, rela.size);
  const count = rela.size / 24;
  for (let i = 0; i < count; i++) {
    const o = i * 24;
    const r_offset = Number(raw.readBigUInt64LE(o));
    const r_info = Number(raw.readBigUInt64LE(o + 8));
    const addend = Number(raw.readBigUInt64LE(o + 16));
    if ((r_info & 0xffffffff) === 1027) reloc.set(r_offset, addend);
  }
}
function readU64(vaddr) {
  if (reloc.has(vaddr)) return reloc.get(vaddr);
  const off = vaddrToOffset(vaddr);
  if (off < 0) return 0;
  return Number(readAt(off, 8).readBigUInt64LE(0));
}
function readCStringAtVaddr(vaddr, max = 512) {
  const off = vaddrToOffset(vaddr);
  if (off < 0) return null;
  const buf = readAt(off, max);
  const end = buf.indexOf(0);
  return buf.toString('utf8', 0, end < 0 ? max : end);
}

const text = sections.find(s => s.name === '.text');
const textRange = [text.addr, text.addr + text.size];

function findString(name) {
  const needle = Buffer.from(name + '\0');
  for (const s of allocSections) {
    if (s.type === 8) continue;
    // search in chunks to bound memory
    const chunk = 16 * 1024 * 1024;
    for (let start = 0; start < s.size; start += chunk) {
      const len = Math.min(chunk + needle.length, s.size - start);
      const buf = readAt(s.offset + start, len);
      const idx = buf.indexOf(needle);
      if (idx >= 0) return s.addr + start + idx;
    }
  }
  return 0;
}

function findTypeInfo(typeName) {
  const strVaddr = findString(typeName);
  if (!strVaddr) return { error: 'type name not found' };
  const relro = sections.find(s => s.name === '.data.rel.ro');
  if (!relro) return { error: 'no .data.rel.ro' };
  const buf = readAt(relro.offset, relro.size);
  // typeinfo layout: [vtable ptr][name ptr]; find u64 == strVaddr
  for (let o = 8; o + 8 <= buf.length; o += 8) {
    const target = relro.addr + o;
    let v;
    if (reloc.has(target)) v = reloc.get(target);
    else v = Number(buf.readBigUInt64LE(o));
    if (v === strVaddr) {
      const typeInfo = target - 8;
      const typeInfoVtable = readU64(typeInfo);
      return { typeName, strVaddr, typeInfo, typeInfoVtable };
    }
  }
  return { error: 'typeinfo object not found' };
}

function findVtables(typeInfoAddr) {
  const relro = sections.find(s => s.name === '.data.rel.ro');
  const buf = readAt(relro.offset, relro.size);
  const out = [];
  for (let o = 8; o + 8 <= buf.length; o += 8) {
    const target = relro.addr + o;
    let v;
    if (reloc.has(target)) v = reloc.get(target);
    else v = Number(buf.readBigUInt64LE(o));
    if (v !== typeInfoAddr) continue;
    const offsetToTop = readU64(target - 8);
    if (offsetToTop !== 0) continue;
    out.push(target + 8); // vtable address point
  }
  return out;
}

function slots(vtable, n = 450) {
  const arr = [];
  for (let i = 0; i < n; i++) {
    const v = readU64(vtable + i * 8);
    if (!v) { arr.push({ slot: i, addr: 0, inText: false }); continue; }
    arr.push({ slot: i, addr: v, inText: v >= textRange[0] && v < textRange[1] });
  }
  return arr;
}

for (const type of types) {
  const ti = findTypeInfo(type);
  if (ti.error) { console.log(type, 'ERROR', ti.error); continue; }
  const vts = findVtables(ti.typeInfo);
  console.log(`\n== ${type} typeinfo=0x${ti.typeInfo.toString(16)} vtables=${vts.length}`);
  for (const vtable of vts) {
    const ss = slots(vtable);
    const codeCount = ss.filter(s => s.inText).length;
    console.log(` vtable=0x${vtable.toString(16)} slots=${ss.length} code=${codeCount}`);
const interesting = ss;
    for (const s of interesting) console.log(`   slot ${s.slot}: 0x${s.addr.toString(16)} ${s.inText ? '' : '(NOT TEXT)'}`);
  }
}
fs.closeSync(fd);
