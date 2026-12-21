-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 114,
  "key": "split_toning",
  "name": "Split Toning",
  "neutral": false,
  "spatial": true,
  "group": "Color",
  "parameters": [
    [
      "shadows_r",
      "Shadows R",
      0,
      -1,
      1,
      0.001
    ],
    [
      "shadows_g",
      "Shadows G",
      0,
      -1,
      1,
      0.001
    ],
    [
      "shadows_b",
      "Shadows B",
      0.2,
      -1,
      1,
      0.001
    ],
    [
      "highlights_r",
      "Highlights R",
      0.2,
      -1,
      1,
      0.001
    ],
    [
      "highlights_g",
      "Highlights G",
      0.1,
      -1,
      1,
      0.001
    ],
    [
      "highlights_b",
      "Highlights B",
      0,
      -1,
      1,
      0.001
    ],
    [
      "balance",
      "Balance",
      0.5,
      0,
      1,
      0.001
    ]
  ],
  "kernel": "core"
}
]=]
