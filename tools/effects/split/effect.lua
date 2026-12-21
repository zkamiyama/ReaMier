-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 70,
  "key": "split",
  "name": "Split",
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
      "angle_deg",
      "Angle Deg",
      30,
      -360,
      360,
      0.001
    ],
    [
      "distance_px",
      "Distance Px",
      10,
      -256,
      256,
      0.001
    ],
    [
      "gap_px",
      "Gap Px",
      5,
      0,
      512,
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
