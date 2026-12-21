-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 139,
  "key": "film_gate_weave",
  "name": "Film Gate Weave",
  "neutral": false,
  "spatial": true,
  "group": "Transform",
  "parameters": [
    [
      "seed",
      "Seed",
      17,
      0,
      65535,
      1
    ],
    [
      "amplitude",
      "Amplitude",
      3,
      0,
      32,
      0.001
    ],
    [
      "rate",
      "Rate",
      12,
      0.1,
      60,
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
