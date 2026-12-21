-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 50,
  "key": "rough_edges",
  "name": "Rough Edges",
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
      "scale",
      "Scale",
      6,
      0.01,
      200,
      0.001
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
