-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 92,
  "key": "light_rays",
  "name": "Light Rays",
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
      "amount",
      "Amount",
      0.5,
      0,
      4,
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
      "samples",
      "Samples",
      16,
      2,
      64,
      1
    ],
    [
      "mode",
      "Mode",
      0,
      0,
      1,
      1,
      [
        "Luma",
        "Color"
      ]
    ]
  ],
  "kernel": "core"
}
]=]
