-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 13,
  "key": "gaussian_blur",
  "name": "Gaussian Blur",
  "neutral": false,
  "spatial": true,
  "parameters": [
    [
      "radius",
      "Radius (px)",
      3,
      0,
      256,
      1
    ],
    [
      "sigma",
      "Sigma (px)",
      1.2,
      0.25,
      128,
      0.01
    ],
    [
      "edges",
      "Edges",
      0,
      0,
      1,
      1,
      [
        "Repeat",
        "Transparent"
      ]
    ]
  ],
  "halo": "first",
  "passes": "gaussian"
}
]=]
