# Mineshaft open-source notices

Mineshaft's native game package is based on these independently maintained upstream projects. Their source, copyright notices, licenses, contributor credits, and media attributions must be retained.

## Luanti engine

- Project: Luanti (formerly Minetest)
- Source: https://github.com/luanti-org/luanti
- Version: 5.18.1
- Pinned commit: \`d4692a50d06084b2ad422a8c6b050693563225af\`
- License: GNU Lesser General Public License v2.1 or later (LGPL-2.1+)
- Copyright: 2010–2026 Perttu Ahola and contributors

Mineshaft uses Luanti's maintained Android application and native voxel engine. Mineshaft-specific packaging changes are applied to a disposable checkout by \`scripts/prepare_android.py\`; the pinned upstream commit itself is not modified.

## VoxeLibre game

- Project: VoxeLibre (formerly MineClone 2)
- Source: https://github.com/VoxeLibre/VoxeLibre
- Pinned commit: \`4492ce6ff8d856daa4567abe2ea689f4e7a39842\`
- Code license: GNU General Public License v3 or later (GPL-3.0-or-later)
- Copyright: Lizzy Fleckenstein, Wuzzy, davedevils and the many project contributors

VoxeLibre's \`LEGAL.md\` explains that its code is GPL-3.0-or-later. Its media are free-licensed; CC BY-SA 3.0 is the general default unless an individual file or mod records a different license. Keep \`LEGAL.md\`, \`CREDITS.md\`, each mod's README/license notices, and all media attribution.

The build changes the copied game's title and description to identify the distribution as Mineshaft powered by VoxeLibre. It does not edit the pinned VoxeLibre source.

## Android distribution identity

- Application ID: \`io.github.adityaravalla027.mineshaft\`
- Upstream Java namespace retained for JNI compatibility: \`net.minetest.minetest\`
- FileProvider and DocumentsProvider authorities are changed to the Mineshaft application ID.
- Mineshaft's launcher icon is an original project asset; it is not a Luanti or Minecraft trademark asset.

## Source availability

The complete corresponding engine and game sources are fetched by \`scripts/bootstrap_upstreams.py\` using immutable commit IDs in \`UPSTREAMS.lock.json\`. Mineshaft-specific Android packaging changes are available in this repository at:

https://github.com/adityaravalla027/Mineshaft/tree/mineshaft-open-source-voxelibre

Do not remove upstream copyright notices, license texts, contributor credits or media attribution. Any redistribution must comply with the applicable LGPL, GPL and individual media licenses.
