-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 180,
  "key": "stabilization",
  "name": "Stabilization",
  "neutral": false,
  "group": "Time",
  "parameters": [
    [
      "step",
      "Step",
      1,
      1,
      16,
      1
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
      "search",
      "Search",
      3,
      1,
      8,
      1
    ],
    [
      "amount",
      "Amount",
      0.5,
      0,
      1,
      0.001
    ],
    [
      "similarity",
      "Rotation and Scale",
      0,
      0,
      1,
      1
    ]
  ],
  "temporal": "stabilize"
}
]=]
