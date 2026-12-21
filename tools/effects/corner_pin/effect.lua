-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 63,
  "key": "corner_pin",
  "name": "Corner Pin",
  "neutral": false,
  "spatial": true,
  "parameters": [
    [
      "top_left_x",
      "Top Left X",
      0.05,
      -2,
      3,
      0.001
    ],
    [
      "top_left_y",
      "Top Left Y",
      0.05,
      -2,
      3,
      0.001
    ],
    [
      "top_right_x",
      "Top Right X",
      0.95,
      -2,
      3,
      0.001
    ],
    [
      "top_right_y",
      "Top Right Y",
      0.05,
      -2,
      3,
      0.001
    ],
    [
      "bottom_right_x",
      "Bottom Right X",
      1,
      -2,
      3,
      0.001
    ],
    [
      "bottom_right_y",
      "Bottom Right Y",
      1,
      -2,
      3,
      0.001
    ],
    [
      "bottom_left_x",
      "Bottom Left X",
      0,
      -2,
      3,
      0.001
    ],
    [
      "bottom_left_y",
      "Bottom Left Y",
      1,
      -2,
      3,
      0.001
    ],
    [
      "direction",
      "Direction",
      0,
      0,
      1,
      1,
      [
        "Forward",
        "Inverse"
      ]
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
