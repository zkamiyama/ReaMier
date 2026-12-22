-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 37,
  "key": "gradient_ramp",
  "name": "Gradient Ramp",
  "neutral": false,
  "spatial": true,
  "parameters": [
    [
      "angle_deg",
      "Angle Deg",
      0,
      -360,
      360,
      0.001
    ],
    [
      "offset",
      "Offset",
      0,
      -2,
      2,
      0.001
    ],
    [
      "scale",
      "Scale",
      1,
      0.01,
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
    ],
    [
      "start_r",
      "Start R",
      0,
      0,
      1,
      0.001
    ],
    [
      "start_g",
      "Start G",
      0,
      0,
      1,
      0.001
    ],
    [
      "start_b",
      "Start B",
      0,
      0,
      1,
      0.001
    ],
    [
      "end_r",
      "End R",
      1,
      0,
      1,
      0.001
    ],
    [
      "end_g",
      "End G",
      1,
      0,
      1,
      0.001
    ],
    [
      "end_b",
      "End B",
      1,
      0,
      1,
      0.001
    ],
    [
      "coverage",
      "Coverage",
      0,
      0,
      1,
      1,
      [
        "Input",
        "Canvas"
      ]
    ],
    [
      "edge_mode",
      "Edges",
      0,
      0,
      2,
      1,
      [
        "Extend",
        "Repeat",
        "Mirror"
      ]
    ]
  ],
  "halo": 0,
  "editor": "ramp"
}
]=]
