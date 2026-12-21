-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 99,
  "key": "image_tiles",
  "name": "Image Tiles",
  "neutral": false,
  "spatial": true,
  "parameters": [
    [
      "scale",
      "Scale",
      6,
      0.01,
      200,
      0.001
    ],
    [
      "progress",
      "Progress",
      0.3,
      0,
      1,
      0.001
    ],
    [
      "seed",
      "Seed",
      13,
      0,
      65535,
      1
    ],
    [
      "mode",
      "Mode",
      0,
      0,
      2,
      1,
      [
        "Balls",
        "Shatter",
        "Cards"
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
