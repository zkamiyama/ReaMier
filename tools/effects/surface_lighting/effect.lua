-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 52,
  "key": "surface_lighting",
  "name": "Surface Lighting",
  "neutral": false,
  "spatial": true,
  "parameters": [
    [
      "radius_px",
      "Radius Px",
      2,
      1,
      8,
      1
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
      "angle_deg",
      "Angle Deg",
      30,
      -360,
      360,
      0.001
    ],
    [
      "material",
      "Material",
      0,
      0,
      2,
      1,
      [
        "Glass",
        "Plastic",
        "Liquid"
      ]
    ],
    [
      "distance_px",
      "Distance Px",
      10,
      -256,
      256,
      0.001
    ],
    [
      "mix",
      "Mix",
      1,
      0,
      1,
      0.001
    ],
    [
      "map_track",
      "Map Track",
      0,
      0,
      512,
      1
    ]
  ],
  "halo": 4096,
  "input": 6
}
]=]
