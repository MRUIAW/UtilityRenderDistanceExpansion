// Compute an Itanium vtable slot for a virtual method declared in a
// LeviLamina generated header. Usage:
//   node tools/vtable-index.js <header.h> <methodName> [baseSlots]
// Assumes a single base class whose virtuals occupy the first baseSlots slots
// and are not overridden by the derived class except the destructor.
const fs = require('fs');
const file = process.argv[2];
const target = process.argv[3];
const baseSlots = Number(process.argv[4] || 0);
const text = fs.readFileSync(file, 'utf8').replace(/\r/g, '');
const start = text.lastIndexOf('// virtual functions');
if (start < 0) { console.error('no virtual section'); process.exit(1); }
const end = text.indexOf('// NOLINTEND', start);
const section = text.slice(start, end);

const re = /virtual\s+([\s\S]*?);/g;
let m, slot = baseSlots, found = -1, index = 0;
while ((m = re.exec(section)) !== null) {
  const decl = m[1].replace(/\s+/g, ' ').trim();
  const isOverride = /override/.test(decl);
  const names = [...decl.matchAll(/([A-Za-z_][A-Za-z0-9_]*)\s*\(/g)];
  const name = names.length ? names[names.length - 1][1] : '';
  const isDtor = /~/.test(decl);
  if (name === target && found < 0) found = slot;
  if (!isOverride && !isDtor) slot++;
  index++;
}
console.log(`target=${target} baseSlots=${baseSlots} declarations=${index} slot=${found}`);
