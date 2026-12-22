-- SPDX-License-Identifier: GPL-3.0-or-later
import Model

def bit (n : Nat) (i : Nat) := n / (2 ^ i) % 2 == 1

def main : IO Unit := do
  for n in [:256] do
    let pass := ReaMier.d3dPreflight (bit n 0) (bit n 1) (bit n 2) (bit n 3)
      (bit n 4) (bit n 5) (bit n 6) (bit n 7)
    IO.println s!"{n} {if pass then 1 else 0}"
