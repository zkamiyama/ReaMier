-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 95,
  "key": "caustics",
  "name": "Caustics",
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
      "speed",
      "Speed",
      1,
      -20,
      20,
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
      "seed",
      "Seed",
      13,
      0,
      65535,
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
      "color_r",
      "Color R",
      1,
      0,
      1,
      0.001
    ],
    [
      "color_g",
      "Color G",
      1,
      0,
      1,
      0.001
    ],
    [
      "color_b",
      "Color B",
      1,
      0,
      1,
      0.001
    ]
  ],
  "kernel": "core"
}
]=]
