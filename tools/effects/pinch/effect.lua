-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 134,
  "key": "pinch",
  "name": "Pinch",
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
      "radius",
      "Radius",
      0.4,
      0.01,
      2,
      0.001
    ],
    [
      "amount",
      "Amount",
      0.5,
      -1,
      1,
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
