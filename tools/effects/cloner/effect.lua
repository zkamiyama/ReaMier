-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 184,
  "key": "cloner",
  "name": "Cloner",
  "neutral": false,
  "spatial": true,
  "group": "Transform",
  "parameters": [
    [
      "mode",
      "Mode",
      2,
      0,
      2,
      1,
      [
        "Linear",
        "Radial",
        "Grid"
      ]
    ],
    [
      "count",
      "Count",
      6,
      1,
      2147483647,
      1
    ],
    [
      "offset_x",
      "Spacing X",
      0.3,
      -2,
      2,
      0.001
    ],
    [
      "offset_y",
      "Spacing Y",
      0.36,
      -2,
      2,
      0.001
    ],
    [
      "columns",
      "Columns",
      3,
      1,
      2147483647,
      1
    ],
    [
      "radius",
      "Radius",
      0.32,
      0,
      2,
      0.001
    ],
    [
      "angle_deg",
      "Start Angle",
      0,
      -3600,
      3600,
      0.01
    ],
    [
      "rotation_deg",
      "Rotation Per Copy",
      0,
      -360,
      360,
      0.01
    ],
    [
      "scale",
      "Scale",
      0.25,
      0.01,
      8,
      0.001
    ],
    [
      "opacity",
      "Opacity",
      1,
      0,
      1,
      0.001
    ],
    [
      "sweep_deg",
      "Sweep Angle",
      360,
      -360,
      360,
      0.01
    ]
  ],
  "halo": 4096
}
]=]
