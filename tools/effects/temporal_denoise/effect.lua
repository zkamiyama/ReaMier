-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 174,
  "key": "temporal_denoise",
  "name": "Temporal Denoise",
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
      "sigma",
      "Sigma",
      0.1,
      0.001,
      1,
      0.001
    ]
  ],
  "temporal": "pair"
}
]=]
