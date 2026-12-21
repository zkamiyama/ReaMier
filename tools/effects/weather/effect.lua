-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 98,
  "key": "weather",
  "name": "Weather",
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
      "seed",
      "Seed",
      13,
      0,
      65535,
      1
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
      "angle_deg",
      "Angle Deg",
      30,
      -360,
      360,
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
        "Rain",
        "Snow",
        "Stars"
      ]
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
