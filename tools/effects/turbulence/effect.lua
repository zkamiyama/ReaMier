-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 143,
  "key": "turbulence",
  "name": "Turbulence",
  "neutral": false,
  "spatial": true,
  "group": "Generate",
  "parameters": [
    [
      "scale",
      "Scale",
      8,
      1,
      256,
      0.001
    ],
    [
      "seed",
      "Seed",
      17,
      0,
      65535,
      1
    ],
    [
      "octaves",
      "Octaves",
      4,
      1,
      8,
      1
    ],
    [
      "speed",
      "Speed",
      1,
      -10,
      10,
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
