-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 66,
  "key": "lens",
  "name": "Lens",
  "neutral": false,
  "spatial": true,
  "parameters": [
    [
      "center_x",
      "Center X",
      0.5,
      -2,
      3,
      0.001
    ],
    [
      "center_y",
      "Center Y",
      0.5,
      -2,
      3,
      0.001
    ],
    [
      "radius",
      "Radius",
      0.35,
      0.001,
      2,
      0.001
    ],
    [
      "power",
      "Power",
      0.6,
      -2,
      2,
      0.001
    ],
    [
      "mode",
      "Mode",
      0,
      0,
      3,
      1,
      [
        "Bulge",
        "Sphere",
        "Magnify",
        "Optics"
      ]
    ],
    [
      "edges",
      "Edges",
      0,
      0,
      3,
      1,
      [
        "Clamp",
        "Transparent",
        "Wrap",
        "Mirror"
      ]
    ]
  ],
  "kernel": "core"
}
]=]
