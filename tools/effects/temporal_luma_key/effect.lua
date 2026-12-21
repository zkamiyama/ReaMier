-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 179,
  "key": "temporal_luma_key",
  "name": "Temporal Luma Key",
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
      "threshold",
      "Threshold",
      0.1,
      0,
      1,
      0.001
    ]
  ],
  "temporal": "past"
}
]=]
