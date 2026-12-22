-- SPDX-License-Identifier: GPL-3.0-or-later
import Model
def bit (b : Bool) := if b then 1 else 0
def main : IO Unit := do
  for m in [:12] do
    for w in [0, 15, 16, 17, 32, 1930] do
      for h in [0, 15, 31, 32, 1920, 2160, 4097, 48] do
        for l in [:4] do
          for a in [false, true] do
            for b in [false, true] do
              for c in [false, true] do
                IO.println s!"{m} {w} {h} {l} {bit a} {bit b} {bit c} {ReaMier.yuvPreviewMode a b c m l w h}"
