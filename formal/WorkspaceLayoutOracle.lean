-- SPDX-License-Identifier: GPL-3.0-or-later
import Model
open ReaMier
def main : IO Unit := do
  for a in [:5] do
    for b in [:5] do
      for c in [:5] do
        for d in [:5] do
          let sides := [a,b,c,d] ++ List.replicate 12 4
          let (project, controls, viewer, timeline, footer) := workspacePlan sides
          let idx (n : Nat) : Int := if n == 16 then -1 else n
          let all := sides.map Int.ofNat ++ [idx project, idx controls, idx viewer, idx timeline, idx footer]
          IO.println (String.intercalate " " (all.map toString))
