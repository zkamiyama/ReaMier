-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 169,
  "key": "echo",
  "name": "Echo",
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
      "decay",
      "Decay",
      0.6,
      0,
      1,
      0.001
    ],
    [
      "samples",
      "Samples",
      3,
      1,
      16,
      1
    ]
  ],
  "temporal": "decay",
  "editor": "weights"
}
]=]
