-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 68,
  "key": "warp",
  "name": "Warp",
  "neutral": false,
  "spatial": true,
  "parameters": [
    [
      "amount",
      "Amount",
      0.5,
      0,
      4,
      0.001
    ],
    [
      "shape",
      "Shape",
      0,
      0,
      2,
      1,
      [
        "Arch",
        "Flag",
        "Fish"
      ]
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
