// Search every AOB constant in src/game/Profile.cpp inside a lib and report hits.
// node tools/find-profile-aobs.js <libminecraftpe.so>
const fs = require('fs');
const libPath = process.argv[2];
if (!libPath) { console.error('usage: node find-profile-aobs.js <lib>'); process.exit(1); }
const src = fs.readFileSync(new URL('../src/game/Profile.cpp', import.meta.url), 'utf8');
const names = ['kAnchor2660', 'kBlockFetch2660', 'kReplication2660', 'kExpansion2660'];
const lib = fs.readFileSync(libPath);
for (const name of names) {
  const m = src.match(new RegExp('constexpr char ' + name + '\\[\\]\\s*=\\s*\\n?\\s*"([^"]+)"'));
  if (!m) { console.log(name, 'MISSING'); continue; }
  const needle = Buffer.from(m[1].trim().split(/\s+/).map(x => parseInt(x, 16)));
  const hits = [];
  let i = lib.indexOf(needle);
  while (i !== -1) { hits.push(i); i = lib.indexOf(needle, i + 1); }
  console.log(name, 'len', needle.length, 'hits', hits.length, hits.slice(0, 5).map(x => '0x' + x.toString(16)).join(','));
}
