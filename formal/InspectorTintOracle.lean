import Model
open ReaMier

def main : IO Unit := do
  for header in [false,true] do
    for base in [0,24,32,128,232,243,255] do
      for label in [0,80,128,220,255] do
        IO.println s!"{if header then 1 else 0} {base} {label} {inspectorTint header base label}"
