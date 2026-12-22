import Model
open ReaMier
def b (v : Bool) : Nat := if v then 1 else 0

def main : IO Unit := do
  for s in [false,true] do
    for t in [false,true] do
      for p in [false,true] do
        for w in [false,true] do
          IO.println s!"status {b s} {b t} {b p} {b w} {mediaStatus s t p w}"
        IO.println s!"frame {b s} {b t} {b p} {b (recordedWorkerFrame s t p)}"
    IO.println s!"backend {b s} {b (backendMenuChange s)}"
