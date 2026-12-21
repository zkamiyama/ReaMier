-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 83,
  "key": "cell_pattern",
  "name": "Cell Pattern",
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
      "evolution",
      "Evolution",
      0,
      -1000,
      1000,
      0.001
    ],
    [
      "mode",
      "Mode",
      0,
      0,
      2,
      1,
      [
        "Cells",
        "Edges",
        "Distance"
      ]
    ]
  ],
  "kernel": "core"
}
]=]
