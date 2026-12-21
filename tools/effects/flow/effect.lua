-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 74,
  "key": "flow",
  "name": "Flow",
  "neutral": false,
  "spatial": true,
  "parameters": [
    [
      "first_x",
      "First X",
      0.25,
      -2,
      3,
      0.001
    ],
    [
      "first_y",
      "First Y",
      0.5,
      -2,
      3,
      0.001
    ],
    [
      "second_x",
      "Second X",
      0.75,
      -2,
      3,
      0.001
    ],
    [
      "second_y",
      "Second Y",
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
      "height",
      "Height",
      0.5,
      -2,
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
