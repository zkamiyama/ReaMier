-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 61,
  "key": "shadow",
  "name": "Shadow",
  "neutral": false,
  "spatial": true,
  "parameters": [
    [
      "distance_px",
      "Distance Px",
      10,
      -256,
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
      "radius_px",
      "Radius Px",
      2,
      1,
      8,
      1
    ],
    [
      "opacity",
      "Opacity",
      0.7,
      0,
      1,
      0.001
    ],
    [
      "shadow_r",
      "Shadow R",
      0,
      0,
      1,
      0.001
    ],
    [
      "shadow_g",
      "Shadow G",
      0,
      0,
      1,
      0.001
    ],
    [
      "shadow_b",
      "Shadow B",
      0,
      0,
      1,
      0.001
    ],
    [
      "mode",
      "Mode",
      0,
      0,
      1,
      1,
      [
        "Parallel",
        "Radial"
      ]
    ],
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
    ]
  ],
  "kernel": "core"
}
]=]
