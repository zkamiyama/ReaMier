-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 75,
  "key": "smear",
  "name": "Smear",
  "neutral": false,
  "spatial": true,
  "parameters": [
    [
      "start_x",
      "Start X",
      0.25,
      -2,
      3,
      0.001
    ],
    [
      "start_y",
      "Start Y",
      0.5,
      -2,
      3,
      0.001
    ],
    [
      "end_x",
      "End X",
      0.75,
      -2,
      3,
      0.001
    ],
    [
      "end_y",
      "End Y",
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
