-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 15,
  "key": "median_filter",
  "name": "Median Filter",
  "neutral": false,
  "spatial": true,
  "parameters": [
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
