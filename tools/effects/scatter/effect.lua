-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 51,
  "key": "scatter",
  "name": "Scatter",
  "neutral": false,
  "spatial": true,
  "parameters": [
    [
      "distance_px",
      "Distance Px",
      10,
      -256,
      256,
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
      "speed",
      "Speed",
      1,
      -20,
      20,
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
