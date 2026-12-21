-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 151,
  "key": "chroma_key",
  "name": "Chroma Key",
  "neutral": false,
  "spatial": true,
  "group": "Matte and transition",
  "parameters": [
    [
      "target_r",
      "Target R",
      0,
      0,
      1,
      0.001
    ],
    [
      "target_g",
      "Target G",
      1,
      0,
      1,
      0.001
    ],
    [
      "target_b",
      "Target B",
      0,
      0,
      1,
      0.001
    ],
    [
      "threshold",
      "Threshold",
      0.5,
      0,
      2,
      0.001
    ],
    [
      "feather",
      "Feather",
      0.7,
      0.001,
      2,
      0.001
    ]
  ],
  "kernel": "core"
}
]=]
