-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 118,
  "key": "zoom_blur",
  "name": "Zoom Blur",
  "neutral": false,
  "spatial": true,
  "group": "Blur and detail",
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
      0.3,
      -1,
      1,
      0.001
    ],
    [
      "samples",
      "Samples",
      9,
      2,
      32,
      1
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
