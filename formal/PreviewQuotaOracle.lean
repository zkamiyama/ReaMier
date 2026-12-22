-- SPDX-License-Identifier: GPL-3.0-or-later
import Model
open ReaMier
def bit (b : Bool) := if b then 1 else 0
def main : IO Unit := do
  for old in [:9] do
    for request in [:9] do
      for other in [:9] do
        IO.println s!"{old} {request} {other} 8 {bit (sharedPreviewAdmit old request 8)} {bit (sharedPreviewAdmit (old+request) other 8)}"
