-- SPDX-License-Identifier: GPL-3.0-or-later
import Model
open ReaMier
def bit (b : Bool) : Nat := if b then 1 else 0
def main : IO Unit := do
  for a in [false,true] do
    for b in [false,true] do
      for c in [false,true] do
        for d in [false,true] do
          IO.println s!"{bit a} {bit b} {bit c} {bit d} {bit (commitProjectFolder a b c d)}"
