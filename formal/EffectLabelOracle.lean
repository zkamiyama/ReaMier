import Model
open ReaMier

def main : IO Unit := do
  let initial := fun key : Nat => if key == 1 then 8 else if key == 3 then 3 else 0
  for readable in [false,true] do
    for id in [1,2,3] do
      for label in List.range 18 do
        for key in [1,2,3] do
          let value := updateEffectLabels readable initial id label key
          let flag : Nat := if readable then 1 else 0
          IO.println s!"{flag} {id} {label} {key} {value}"
