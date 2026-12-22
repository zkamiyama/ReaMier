-- SPDX-License-Identifier: GPL-3.0-or-later
import Model
open ReaMier
def bit (x : Bool) : Nat := if x then 1 else 0
def main : IO Unit := do
  for r in [false,true] do
    for c in [:4] do
      for e in [:4] do
        for id in [:4] do
          IO.println s!"{bit r} {c} {e} {id} {bit (viewerTraceOwns r c e id)}"
  for current in [false,true] do
    for success in [false,true] do
      IO.println s!"2 {bit current} {bit success} 0 {viewerTraceCompletion current success}"
