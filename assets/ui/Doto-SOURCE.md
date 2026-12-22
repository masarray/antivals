The display sprite outlines are derived from Doto Black weight 900, the same exact
static font already used by ArSonMix: masarray/arsonmix
assets/fx/sonku-native/flagship-v2/Doto.ttf, git blob
cecf379275ab521274d5fb5e63076ca5518370bf. Original upstream:
https://github.com/oliverlalan/Doto. SIL OFL 1.1 (Doto-OFL.txt).

Only 0–9 and U+2212 outlines are needed. Coordinates are font units (1000/em);
the original glyph contours are not modified. Generate the JSON using
fontTools TTFont.getBestCmap(), getGlyphSet(), SVGPathPen and BoundsPen as in
the build-time asset derivation. No external runtime font, rasterizer or
network access is required.

The display atlas now also contains unmodified outlines for A–G, other Latin display letters, ASCII #/b, m and slash, from the same exact Black font. The additional outlines are in `doto-black-display-paths.json`. No runtime font installation is required.
