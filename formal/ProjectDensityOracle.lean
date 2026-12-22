import Model
open ReaMier
def b (v : Bool) : Nat := if v then 1 else 0

def main : IO Unit := do
  for raw in ["", "1:compact", "1:comfortable", "2:comfortable", "Comfortable", "1:comfortable "] do
    IO.println s!"density\t{raw}\t{projectDensityPitch raw}"
  for focused in [false,true] do
    for rows in [false,true] do
      for modified in [false,true] do
        for pointer in [false,true] do
          IO.println s!"ready {b focused} {b rows} {b modified} {b pointer} {b (projectKeyReady focused rows modified pointer)}"
  for count in [0,1,2,7,101] do
    for index in [0,1,2,6,100,101] do
      for top in [0,1,3,21] do
        for action in [1,2,3,4] do
          IO.println s!"target {count} {index} {top} {action} {projectKeyMove count index top action}"
        for page in [1,2,6,40] do
          IO.println s!"reveal {count} {index} {top} {page} {projectKeepVisible count index top page}"
