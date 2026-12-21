-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 79,
  "key": "bezier_warp",
  "name": "Bezier Warp",
  "neutral": false,
  "spatial": true,
  "parameters": [
    [
      "top_a",
      "Top A",
      0.1,
      -2,
      2,
      0.001
    ],
    [
      "top_b",
      "Top B",
      0,
      -2,
      2,
      0.001
    ],
    [
      "bottom_a",
      "Bottom A",
      0,
      -2,
      2,
      0.001
    ],
    [
      "bottom_b",
      "Bottom B",
      0,
      -2,
      2,
      0.001
    ],
    [
      "left_a",
      "Left A",
      0,
      -2,
      2,
      0.001
    ],
    [
      "left_b",
      "Left B",
      0,
      -2,
      2,
      0.001
    ],
    [
      "right_a",
      "Right A",
      0,
      -2,
      2,
      0.001
    ],
    [
      "right_b",
      "Right B",
      0,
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
