-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 76,
  "key": "tile",
  "name": "Tile",
  "neutral": false,
  "spatial": true,
  "parameters": [
    [
      "columns",
      "Columns",
      3,
      0.1,
      100,
      0.001
    ],
    [
      "rows",
      "Rows",
      3,
      0.1,
      100,
      0.001
    ],
    [
      "offset_x",
      "Offset X",
      0,
      -2,
      3,
      0.001
    ],
    [
      "offset_y",
      "Offset Y",
      0,
      -2,
      3,
      0.001
    ],
    [
      "pattern",
      "Pattern",
      0,
      0,
      2,
      1,
      [
        "Repeat",
        "Mirror",
        "Hex"
      ]
    ],
    [
      "angle_deg",
      "Angle Deg",
      30,
      -360,
      360,
      0.001
    ]
  ],
  "kernel": "core"
}
]=]
