import Model
open ReaMier
def bit (b : Bool) : Nat := if b then 1 else 0
def main : IO Unit := do
  for used in [0, 2, 8, 11] do
    for pending in [0, 2, 4] do
      for retiring in [0, 2, 4] do
        for size in [0, 1, 4, 8, 15] do
          for slots in [0, 3, 4] do
            IO.println s!"r {used} {pending} {retiring} {size} 12 {slots} 4 {bit (viewerResidentRoom used pending retiring size 12 slots 4)}"
  for scope in [false,true] do
    for time in [false,true] do
      for format in [false,true] do
        for complete in [false,true] do
          for current in [false,true] do
            IO.println s!"h {bit scope} {bit time} {bit format} {bit complete} {bit current} {bit (viewerResidentHit scope time format complete current)}"
