import Model
open ReaMier

def bit (b : Bool) : Nat := if b then 1 else 0

def main : IO Unit := do
  for a in [:2] do
    for b in [:2] do
      for r in [:3] do
        for w in [:3] do
          for l in [:3] do
            for c in [:3] do
              for d in [:3] do
                for p in [false,true] do
                  for q in [false,true] do
                    IO.println s!"{a} {b} {r} {w} {l} {c} {d} {bit p} {bit q} {bit (viewerRequestAccept a b r w l c d p q)} {bit (viewerFastPresent p q)} {bit (viewerRenew p r l c d)}"
