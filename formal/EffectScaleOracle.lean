import Model
open ReaMier
def main : IO Unit := do
  for w in [190:551] do
    let (n,d) := effectDockScale w
    let layout := w*d/n
    let h := 241*d/n
    IO.println s!"{w} {layout} {h} {n} {d}"
