-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 44,
  "key": "cross_blur",
  "name": "Cross Blur",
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
      "vertical_share",
      "Vertical Share",
      0.5,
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
