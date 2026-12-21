-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 111,
  "key": "gamut_compression",
  "name": "Gamut Compression",
  "neutral": false,
  "spatial": true,
  "group": "Color",
  "parameters": [
    [
      "threshold",
      "Threshold",
      0.2,
      0,
      1,
      0.001
    ],
    [
      "limit",
      "Limit",
      0.5,
      0.01,
      4,
      0.001
    ]
  ],
  "kernel": "core"
}
]=]
