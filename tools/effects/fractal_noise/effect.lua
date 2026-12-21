-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 48,
  "key": "fractal_noise",
  "name": "Fractal Noise",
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
      "type",
      "Type",
      0,
      0,
      2,
      1,
      [
        "Cloud",
        "Turbulence",
        "Ridge"
      ]
    ],
    [
      "persistence",
      "Persistence",
      0.5,
      0.01,
      0.99,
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
