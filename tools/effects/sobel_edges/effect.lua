-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 17,
  "key": "sobel_edges",
  "name": "Sobel Edges",
  "neutral": false,
  "spatial": true,
  "parameters": [
    [
      "strength",
      "Strength",
      1,
      0,
      4,
      0.001
    ],
    [
      "mix",
      "Mix",
      1,
      0,
      1,
      0.001
    ],
    [
      "edges",
      "Edges",
      0,
      0,
      1,
      1,
      [
        "Repeat",
        "Transparent"
      ]
    ]
  ],
  "kernel": "core"
}
]=]
