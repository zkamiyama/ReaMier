import Model
open ReaMier
def bit (b : Bool) : Nat := if b then 1 else 0
def main : IO Unit := do
  for held in [false,true] do
    for consume in [false,true] do
      IO.println s!"{bit held} {bit consume} {bit (previewLeaseAllowsRender held)} {bit (previewLeaseAllowsConsume held consume)}"
