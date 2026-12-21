-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 72,
  "key": "turbulent_displace",
  "name": "Turbulent Displace",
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
      "octaves",
      "Octaves",
      5,
      1,
      9,
      1
    ],
    [
      "evolution",
      "Evolution",
      0,
      -1000,
      1000,
      0.001
    ],
    [
      "speed",
      "Speed",
      1,
      -20,
      20,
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
      "distance_px",
      "Distance Px",
      10,
      -256,
      256,
      0.001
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
