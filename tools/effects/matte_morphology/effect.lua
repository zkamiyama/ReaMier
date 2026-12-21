-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 18,
  "key": "matte_morphology",
  "name": "Matte Morphology",
  "neutral": false,
  "spatial": true,
  "parameters": [
    [
      "radius",
      "Radius (px)",
      1,
      0,
      8,
      1
    ],
    [
      "mode",
      "Mode",
      0,
      0,
      1,
      1,
      [
        "Expand",
        "Contract"
      ]
    ],
    [
      "edges",
      "Edges",
      1,
      0,
      1,
      1,
      [
        "Repeat",
        "Transparent"
      ]
    ]
  ],
  "kernel": "core"
}
]=]
