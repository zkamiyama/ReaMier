-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 35,
  "key": "checkerboard",
  "name": "Checkerboard",
  "neutral": false,
  "spatial": true,
  "parameters": [
    [
      "size_px",
      "Size Px",
      32,
      2,
      2048,
      1
    ],
    [
      "offset_x",
      "Offset X",
      0,
      -4096,
      4096,
      1
    ],
    [
      "offset_y",
      "Offset Y",
      0,
      -4096,
      4096,
      1
    ],
    [
      "mix",
      "Mix",
      1,
      0,
      1,
      0.001
    ],
    [
      "height_px",
      "Height Px",
      32,
      1,
      2048,
      1
    ],
    [
      "dark_r",
      "Dark R",
      0,
      0,
      1,
      0.001
    ],
    [
      "dark_g",
      "Dark G",
      0,
      0,
      1,
      0.001
    ],
    [
      "dark_b",
      "Dark B",
      0,
      0,
      1,
      0.001
    ],
    [
      "light_r",
      "Light R",
      1,
      0,
      1,
      0.001
    ],
    [
      "light_g",
      "Light G",
      1,
      0,
      1,
      0.001
    ],
    [
      "light_b",
      "Light B",
      1,
      0,
      1,
      0.001
    ],
    [
      "coverage",
      "Coverage",
      0,
      0,
      1,
      1,
      [
        "Input",
        "Canvas"
      ]
    ]
  ],
  "kernel": "core"
}
]=]
