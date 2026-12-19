// Compute candidate member offsets from LeviLamina generated headers.
// Usage: node tools/levilamina-offsets.js <header.h> [--start 8]
const fs = require('fs');

const file = process.argv[2];
const startArg = process.argv.indexOf('--start');
const start = startArg >= 0 ? Number(process.argv[startArg + 1]) : 8;

let text = fs.readFileSync(file, 'utf8');
const begin = text.lastIndexOf('// member variables');
if (begin < 0) { console.error('no member variables section'); process.exit(1); }
const end = text.indexOf('// NOLINTEND', begin);
let block = text.slice(begin, end);
// strip line comments
block = block.replace(/\/\/[^\n]*/g, '');

// find TypedStorage<...> name; tokens
const re = /TypedStorage\s*</g;
let off = start;
let m;
const rows = [];
while ((m = re.exec(block)) !== null) {
    // balanced angle brackets starting at m.index + 'TypedStorage'.length
    let i = block.indexOf('<', m.index);
    let depth = 0, j = i;
    for (; j < block.length; j++) {
        const c = block[j];
        if (c === '<') depth++;
        else if (c === '>') { depth--; if (depth === 0) { j++; break; } }
    }
    const inner = block.slice(i + 1, j - 1);
    // split top-level commas
    const parts = [];
    let d = 0, cur = '';
    for (const c of inner) {
        if (c === '<') d++;
        if (c === '>') d--;
        if (c === ',' && d === 0) { parts.push(cur); cur = ''; }
        else cur += c;
    }
    parts.push(cur);
    const align = parseInt(parts[0].trim(), 10);
    const size = parseInt(parts[1].trim(), 10);
    // name: identifier followed by ';' after the closing '>'
    const rest = block.slice(j);
    const nm = rest.match(/^\s*([A-Za-z_][A-Za-z0-9_]*)\s*(?:\[\d+\])?\s*;/);
    if (!Number.isFinite(align) || !Number.isFinite(size) || !nm) { re.lastIndex = j; continue; }
    if (align > 0 && off % align !== 0) off += align - (off % align);
    rows.push({ offset: off, size, align, name: nm[1], type: parts.slice(2).join(',').trim() });
    off += size;
    re.lastIndex = j;
}
for (const r of rows) {
    console.log(`0x${r.offset.toString(16).padStart(4, '0')}  +0x${r.size.toString(16).padStart(3, '0')}  ${r.name}`);
}
console.log(`total=${off} (0x${off.toString(16)})`);
