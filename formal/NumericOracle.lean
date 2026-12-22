import Model
open ReaMier

def bit (b : Bool) : Nat := if b then 1 else 0

def routeLabel : NumericCurveRoute → String
  | .blocked => "blocked"
  | .native => "native"
  | .create => "create"
  | .static => "static"

def main : IO Unit := do
  for current in [false,true] do
    for finished in [false,true] do
      for valid in [false,true] do
        for changed in [false,true] do
          IO.println s!"{bit current} {bit finished} {bit valid} {bit changed} {bit (numericCommit current finished valid changed)}"

  for w in List.range 805 do
    let width := w + 220
    let (value, previous, next) := effectControlColumns width
    IO.println s!"width {width} {value} {previous} {next} {effectControlKeyWidth width}"

  for readOnly in [false,true] do
    IO.println s!"propertyOffset {bit readOnly} {effectControlValueOffset readOnly}"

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

  for bound in [false,true] do
    for active in [false,true] do
      for legacy in [false,true] do
        for keyAction in [false,true] do
          IO.println s!"curve {bit bound} {bit active} {bit legacy} {bit keyAction} {routeLabel (numericCurveRoute bound active legacy keyAction)}"

  for active in [false,true] do
    for items in List.range 3 do
      for points in List.range 4 do
        IO.println s!"nativeDuplicate {bit active} {items} {points} {bit (nativeDuplicateAllowed active items points)}"

  for active in [false,true] do
    for searching in [false,true] do
      for matched in [false,true] do
        IO.println s!"searchRow {bit active} {bit searching} {bit matched} {bit (searchRowVisible active searching matched)}"

  for eligible in [false,true] do
    for target in [false,true] do
      for linked in [false,true] do
        IO.println s!"nativeBound {bit eligible} {bit target} {bit linked} {bit (videoNativeBound eligible target linked)}"
