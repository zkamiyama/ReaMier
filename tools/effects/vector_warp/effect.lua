-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 136,
  "key": "vector_warp",
  "name": "Vector Warp",
  "neutral": false,
  "spatial": true,
  "group": "Transform",
  "parameters": [
    [
      "map_track",
      "Map Track",
      0,
      0,
      512,
      1
    ],
    [
      "scale",
      "Scale",
      8,
      -128,
      128,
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
  "halo": 4096,
  "input": 0
}
]=]
