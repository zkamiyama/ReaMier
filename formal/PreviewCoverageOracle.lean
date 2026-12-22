import Model
open ReaMier

def bit (b : Bool) : Nat := if b then 1 else 0
def main : IO Unit := do
  for owner in [false, true] do
    for ready in [false, true] do
      for complete in [false, true] do
        for grid in [false, true] do
          IO.println s!"gate {bit owner} {bit ready} {bit complete} {bit grid} {bit (visiblePreviewCell owner ready complete grid)}"
  for w in ([0, 1, 7, 80, 8192] : List Int) do
    for a in ([-1, 0, 1, 8, 79, 81, 8200] : List Int) do
      for b in ([-1, 0, 1, 8, 79, 81, 8200] : List Int) do
        IO.println s!"clip {a} {b} {w} {boundPreviewPixel a w} {boundPreviewPixel b w}"
