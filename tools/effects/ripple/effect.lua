-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 71,
  "key": "ripple",
  "name": "Ripple",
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
      "radius",
      "Radius",
      0.35,
      0.001,
      2,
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
      "speed",
      "Speed",
      1,
      -20,
      20,
      0.001
    ],
    [
      "phase",
      "Phase",
      0,
      -100,
      100,
      0.001
    ],
    [
      "count",
      "Count",
      8,
      1,
      64,
      1
    ],
    [
      "decay",
      "Decay",
      0.4,
      0,
      1,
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
