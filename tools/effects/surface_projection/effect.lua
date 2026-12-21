-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 81,
  "key": "surface_projection",
  "name": "Surface Projection",
  "neutral": false,
  "spatial": true,
  "parameters": [
    [
      "center_x",
      "Center X",
      0.5,
      -2,
      3,
      0.001
    ],
    [
      "center_y",
      "Center Y",
      0.5,
      -2,
      3,
      0.001
    ],
    [
      "radius",
      "Radius",
      0.35,
      0.001,
      2,
      0.001
    ],
    [
      "shape",
      "Shape",
      0,
      0,
      3,
      1,
      [
        "Sphere",
        "Cylinder",
        "Cube",
        "Plane"
      ]
    ],
    [
      "yaw",
      "Yaw",
      25,
      -360,
      360,
      0.001
    ],
    [
      "pitch",
      "Pitch",
      10,
      -360,
      360,
      0.001
    ],
    [
      "perspective",
      "Perspective",
      0.3,
      0,
      0.8,
      0.001
    ],
    [
      "shading",
      "Shading",
      0.4,
      0,
      1,
      0.001
    ]
  ],
  "kernel": "core"
}
]=]
