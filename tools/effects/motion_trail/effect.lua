-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 171,
  "key": "motion_trail",
  "name": "Motion Trail",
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
      "samples",
      "Samples",
      4,
      1,
      16,
      1
    ]
  ],
  "temporal": "trail",
  "editor": "weights"
}
]=]
