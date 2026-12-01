# Galaxy 3.0 Bubble & LiveArea Artwork

On 2026-12-01 the four packaged PS Vita bubble and LiveArea PNGs (`icon0.png`, `pic0.png`,
`livearea/contents/bg.png`, `livearea/contents/startup.png`) were updated with approved community
Contributor artwork from PR #46 (`BetterWinds`), and `template.xml` was bumped to `content-rev="6"`
so existing PS Vita installs refresh the LiveArea cache:

- `icon0.png` (128×128, 8-bit 256-colour palette PNG, opaque): Home Screen bubble featuring Mario reaching forward through a cosmic swirl.
- `livearea/contents/bg.png` (840×500, 8-bit 256-colour palette PNG, opaque): LiveArea background featuring Mario & Luma soaring over a starfield backdrop.
- `livearea/contents/startup.png` (280×158, 8-bit 256-colour palette PNG with `tRNS` palette alpha): crisp Super Mario Galaxy 3D title emblem with clean transparent silhouette.
- `pic0.png` (960×544, 8-bit 256-colour palette PNG, opaque): full-screen cosmic launch splash with the centered Super Mario Galaxy 3D title emblem.

Legacy note: `livearea/contents/settings.png` (Contributor artwork from 2026-11-17) remains in the tree untouched and is not packaged into the VPK (Settings live inside the game). Do not accidentally regenerate or overwrite these approved PNGs with neutral fallback art.
