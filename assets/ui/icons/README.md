# ReaMier Viewer SVG provenance

- `lock.svg`, `picker.svg`, `more.svg`: unmodified source bytes from upstream [Lucide b13ca52](https://github.com/lucide-icons/lucide/tree/b13ca521ef61ef05e1ec08b9535d45e082168c6d/icons), upstream filenames `lock.svg`, `pipette.svg`, `chevron-right.svg` respectively. The pinned [full license](LUCIDE-LICENSE) identifies the Lock and Chevron Right Feather-derived MIT shapes and contains Lucide's ISC notice for Pipette.
- Other SVG files are original Viewer UI geometry based on ReaMier's #40 shapes, GPL-3.0-or-later. The orange/blue colors used in Adobe guide annotations are not source assets.
- `tools/generate_viewer_icons.py` transforms only these repo SVGs into alpha masks at build time. No arbitrary SVG input, web access, Cairo, WebView, or runtime SVG parser is used.
