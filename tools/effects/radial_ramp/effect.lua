-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 38,
  "key": "radial_ramp",
  "name": "Radial Ramp",
  "neutral": false,
  "spatial": true,
  "parameters": [
    [
      "center_x",
      "Center X",
      0.5,
      -1,
      2,
      0.001
    ],
    [
      "center_y",
      "Center Y",
      0.5,
      -1,
      2,
      0.001
    ],
    [
      "radius",
      "Radius",
      0.5,
      0.001,
      3,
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
    ]
  ],
  "halo": 0,
  "editor": "ramp"
}
]=]
