-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 102,
  "key": "readout",
  "name": "Readout",
  "neutral": false,
  "spatial": true,
  "parameters": [
    [
      "mode",
      "Mode",
      0,
      0,
      1,
      1,
      [
        "Timecode",
        "Number"
      ]
    ],
    [
      "value",
      "Value",
      123,
      -999999,
      999999,
      1
    ],
    [
      "origin_x",
      "Origin X",
      0.05,
      -2,
      3,
      0.001
    ],
    [
      "origin_y",
      "Origin Y",
      0.1,
      -2,
      3,
      0.001
    ],
    [
      "height_px",
      "Height Px",
      48,
      4,
      1024,
      0.001
    ],
    [
      "color_r",
      "Color R",
      1,
      0,
      1,
      0.001
    ],
    [
      "color_g",
      "Color G",
      1,
      0,
      1,
      0.001
    ],
    [
      "color_b",
      "Color B",
      1,
      0,
      1,
      0.001
    ]
  ],
  "halo": 0,
  "editor": "caption"
}
]=]
