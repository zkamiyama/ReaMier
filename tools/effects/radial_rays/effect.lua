-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 150,
  "key": "radial_rays",
  "name": "Radial Rays",
  "neutral": false,
  "spatial": true,
  "group": "Generate",
  "parameters": [
    [
      "center_x",
      "Center X",
      0.5,
      0,
      1,
      0.001
    ],
    [
      "center_y",
      "Center Y",
      0.5,
      0,
      1,
      0.001
    ],
    [
      "rays",
      "Rays",
      16,
      1,
      128,
      1
    ],
    [
      "phase",
      "Phase",
      0,
      -360,
      360,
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
