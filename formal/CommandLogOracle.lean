import Model
open ReaMier

def main : IO Unit := do
  for a in [0,1,2,64,95,96,97,383,384] do
    for c in [0,1,2,95,96,97,384,385] do
      for b in [0,1,7,96] do
        IO.println s!"{a} {c} {b} {commandLogRows a c b}"
