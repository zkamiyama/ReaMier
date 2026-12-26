import Model
open ReaMier
def bit (b : Bool) : Nat := if b then 1 else 0
def main : IO Unit := do
  for scope in [false,true] do
    for retained in [false,true] do
      for complete in [false,true] do
        for marked in [false,true] do
          IO.println s!"r {bit scope} {bit retained} {bit complete} {bit marked} {bit (nativeCoverageReady scope retained complete marked)}"
  for frame in [-6,-1,0,1,6] do
    for left in [-7,-1,0,1,6,7] do
      for duration in [1,2,7] do
        IO.println s!"i {frame} {left} {left+duration} {bit (nativeCoverageCell frame left (left+duration))}"
  for known in [false,true] do
    for same in [false,true] do
      IO.println s!"s {bit known} {bit same} {bit (viewerOriginalMatch known same)}"
