-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 49,
  "key": "dust_removal",
  "name": "Dust Removal",
  "neutral": false,
  "spatial": true,
  "parameters": [
    [
      "radius_px",
      "Radius Px",
      2,
      1,
      8,
      1
    ],
    [
      "threshold",
      "Threshold",
      0.2,
      0,
      1,
      0.001
    ],
    [
      "mix",
      "Mix",
      1,
      0,
      1,
      0.001
    ]
  ],
  "kernel": "core"
}
]=]
