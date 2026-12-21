-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 110,
  "key": "luma_roll_off",
  "name": "Luma Roll Off",
  "neutral": false,
  "spatial": true,
  "group": "Color",
  "parameters": [
    [
      "knee",
      "Knee",
      0.4,
      0,
      4,
      0.001
    ],
    [
      "shoulder",
      "Shoulder",
      0.4,
      0.01,
      4,
      0.001
    ]
  ],
  "kernel": "core"
}
]=]
