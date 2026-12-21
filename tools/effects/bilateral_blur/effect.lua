-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 119,
  "key": "bilateral_blur",
  "name": "Bilateral Blur",
  "neutral": false,
  "spatial": true,
  "group": "Blur and detail",
  "parameters": [
    [
      "radius",
      "Radius",
      3,
      1,
      8,
      1
    ],
    [
      "sigma",
      "Sigma",
      0.2,
      0.01,
      2,
      0.001
    ],
    [
      "spatial_sigma",
      "Spatial Sigma",
      2,
      0.1,
      8,
      0.001
    ]
  ],
  "kernel": "core"
}
]=]
