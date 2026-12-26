// Authoring helper only. Run with @resvg/resvg-js 2.6.2 installed.
// Archived clipboard studies only. The compact controls draw their glyphs
// natively. The Arc mark is rebuilt by windows/make_icon.py and macos/make_icns.py.
const { Resvg } = require('@resvg/resvg-js');
const fs = require('node:fs');
const path = require('node:path');
for (const name of ['photo','type','folder']) {
    const base = path.join(__dirname, 'clip-' + name);
    const svg = new Resvg(fs.readFileSync(base + '.svg'));
    fs.writeFileSync(base + '.png',svg.render().asPng());
}
