-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 112,
  "key": "selective_color",
  "name": "Selective Color",
  "neutral": false,
  "spatial": true,
  "group": "Color",
  "parameters": [
    [
      "target_r",
      "Target R",
      1,
      0,
      1,
      0.001
    ],
    [
      "target_g",
      "Target G",
      0,
      0,
      1,
      0.001
    ],
    [
      "target_b",
      "Target B",
      0,
      0,
      1,
      0.001
    ],
    [
      "range",
      "Range",
      0.8,
      0.01,
      2,
      0.001
    ],
    [
      "shift_r",
      "Shift R",
      0,
      -1,
      1,
      0.001
    ],
    [
      "shift_g",
      "Shift G",
      0.15,
      -1,
      1,
      0.001
    ],
    [
      "shift_b",
      "Shift B",
      0,
      -1,
      1,
      0.001
    ]
  ],
  "kernel": "core"
}
]=]
