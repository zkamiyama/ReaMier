-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 137,
  "key": "chromatic_aberration",
  "name": "Chromatic Aberration",
  "neutral": false,
  "spatial": true,
  "group": "Transform",
  "parameters": [
    [
      "center_x",
      "Center X",
      0.5,
      0,
      1,
      0.001
    ],
    [
      "center_y",
      "Center Y",
      0.5,
      0,
      1,
      0.001
    ],
    [
      "amount",
      "Amount",
      0.05,
      -0.5,
      0.5,
      0.001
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
