import Model
open ReaMier

def bit (b : Bool) : Nat := if b then 1 else 0

def main : IO Unit := do
  for current in [false,true] do
    for finished in [false,true] do
      for valid in [false,true] do
        for changed in [false,true] do
          IO.println s!"{bit current} {bit finished} {bit valid} {bit changed} {bit (numericCommit current finished valid changed)}"

  for w in List.range 805 do
    let width := w + 220
    let (value, previous, next) := effectControlColumns width
    IO.println s!"width {width} {value} {previous} {next}"

  for present in [false,true] do
    for visible in [false,true] do
      IO.println s!"envelope {bit present} {bit visible} {bit (toggleFxEnvelopeVisibility present visible)}"

  for j in List.range 129 do
    let delta := Int.ofNat j - 64
    for k in List.range 7 do
      let old := Int.ofNat k - 3
      for changed in [false,true] do
        let (ticks, residual) := ladderPixels delta old changed
        IO.println s!"ladder {delta} {old} {bit changed} {ticks} {residual}"
