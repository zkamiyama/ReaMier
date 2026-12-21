-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 97,
  "key": "particles",
  "name": "Particles",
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
      "count",
      "Count",
      32,
      1,
      256,
      1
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
      "gravity",
      "Gravity",
      0.3,
      -2,
      2,
      0.001
    ],
    [
      "spread",
      "Spread",
      0.6,
      0,
      2,
      0.001
    ],
    [
      "width_px",
      "Width Px",
      3,
      0.1,
      256,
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
    ],
    [
      "lifetime",
      "Lifetime",
      2,
      0.1,
      20,
      0.001
    ],
    [
      "mode",
      "Mode",
      0,
      0,
      3,
      1,
      [
        "Dots",
        "Mercury",
        "Bubbles",
        "Stars"
      ]
    ]
  ],
  "halo": 0,
  "editor": "profile"
}
]=]
