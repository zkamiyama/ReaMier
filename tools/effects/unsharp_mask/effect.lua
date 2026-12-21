-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 16,
  "key": "unsharp_mask",
  "name": "Unsharp Mask",
  "neutral": false,
  "spatial": true,
  "parameters": [
    [
      "radius",
      "Radius (px)",
      2,
      0,
      8,
      1
    ],
    [
      "amount",
      "Amount",
      0.8,
      0,
      4,
      0.001
    ],
    [
      "threshold",
      "Threshold",
      0.02,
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
