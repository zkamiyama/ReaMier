-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 69,
  "key": "bend",
  "name": "Bend",
  "neutral": false,
  "spatial": true,
  "parameters": [
    [
      "start_x",
      "Start X",
      0.5,
      -2,
      3,
      0.001
    ],
    [
      "start_y",
      "Start Y",
      1,
      -2,
      3,
      0.001
    ],
    [
      "end_x",
      "End X",
      0.5,
      -2,
      3,
      0.001
    ],
    [
      "end_y",
      "End Y",
      0,
      -2,
      3,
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
