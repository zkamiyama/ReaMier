-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 41,
  "key": "color_shift",
  "name": "Color Shift",
  "neutral": false,
  "spatial": true,
  "parameters": [
    [
      "shift_px",
      "Shift Px",
      8,
      -2048,
      2048,
      0.001
    ],
    [
      "green_px",
      "Green Px",
      0,
      -2048,
      2048,
      0.001
    ],
    [
      "blue_px",
      "Blue Px",
      -8,
      -2048,
      2048,
      0.001
    ],
    [
      "mix",
      "Mix",
      1,
      0,
      1,
      0.001
    ]
  ],
  "kernel": "core"
}
]=]
