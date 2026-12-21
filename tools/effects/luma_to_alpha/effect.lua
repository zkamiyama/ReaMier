-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 115,
  "key": "luma_to_alpha",
  "name": "Luma To Alpha",
  "neutral": false,
  "spatial": true,
  "group": "Color",
  "parameters": [
    [
      "black",
      "Black",
      0,
      0,
      1,
      0.001
    ],
    [
      "white",
      "White",
      1,
      0,
      1,
      0.001
    ],
    [
      "invert",
      "Invert",
      0,
      0,
      1,
      1
    ]
  ],
  "kernel": "core"
}
]=]
