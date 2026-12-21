-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 14,
  "key": "directional_blur",
  "name": "Directional Blur",
  "neutral": false,
  "spatial": true,
  "parameters": [
    [
      "radius",
      "Half Length (px)",
      3,
      0,
      256,
      1
    ],
    [
      "angle",
      "Direction (deg)",
      0,
      -180,
      180,
      0.1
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
  "halo": "directional"
}
]=]
