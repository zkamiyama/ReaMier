-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 12,
  "key": "box_blur",
  "name": "Box Blur",
  "neutral": false,
  "spatial": true,
  "parameters": [
    [
      "radius_x",
      "Horizontal Radius (px)",
      2,
      0,
      256,
      1
    ],
    [
      "radius_y",
      "Vertical Radius (px)",
      2,
      0,
      256,
      1
    ],
    [
      "edges",
      "Edges",
      0,
      0,
      1,
      1,
      [
        "Repeat",
        "Transparent"
      ]
    ]
  ],
  "halo": "second",
  "passes": "box"
}
]=]
