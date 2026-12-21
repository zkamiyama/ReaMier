-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 176,
  "key": "adaptive_motion_blur",
  "name": "Adaptive Motion Blur",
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
    ]
  ],
  "temporal": "motion"
}
]=]
