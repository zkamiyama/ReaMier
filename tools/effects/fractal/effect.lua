-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 84,
  "key": "fractal",
  "name": "Fractal",
  "neutral": false,
  "spatial": true,
  "parameters": [
    [
      "center_x",
      "Center X",
      0.5,
      -2,
      3,
      0.001
    ],
    [
      "center_y",
      "Center Y",
      0.5,
      -2,
      3,
      0.001
    ],
    [
      "zoom",
      "Zoom",
      1,
      0.1,
      1000,
      0.001
    ],
    [
      "type",
      "Type",
      0,
      0,
      1,
      1,
      [
        "Mandelbrot",
        "Julia"
      ]
    ],
    [
      "constant_x",
      "Constant X",
      -0.8,
      -2,
      3,
      0.001
    ],
    [
      "constant_y",
      "Constant Y",
      0.156,
      -2,
      3,
      0.001
    ],
    [
      "iterations",
      "Iterations",
      64,
      4,
      256,
      1
    ]
  ],
  "kernel": "core"
}
]=]
