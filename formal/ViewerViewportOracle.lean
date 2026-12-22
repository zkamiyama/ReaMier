import Model
open ReaMier
def bit (b : Bool) : Nat := if b then 1 else 0
def main : IO Unit := do
  for i in [:16] do
    IO.println s!"route {i} {bit (viewportPostDisplay (i.testBit 0) (i.testBit 1) (i.testBit 2) (i.testBit 3))}"
  for f in [1,2,4] do
    for p in [:24*f] do
      IO.println s!"sample {f} {p} {viewportCenterTexel p f}"
  for n in [1,2,3,4] do
    for p in [:n] do
      IO.println s!"part {n} {p} {viewportCenterTexel p n}"
