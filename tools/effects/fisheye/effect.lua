-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 138,
  "key": "fisheye",
  "name": "Fisheye",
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
      "strength",
      "Strength",
      1,
      0.01,
      4,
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
