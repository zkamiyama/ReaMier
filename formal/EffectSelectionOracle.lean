import Model

open ReaMier

def showList (xs : List Nat) : String :=
  if xs.isEmpty then "-" else String.intercalate "," (xs.map toString)

def main : IO Unit := do
  let snapshots := [[],[1],[2],[3],[1,2],[2,1],[1,3],[3,1],[2,3],[3,2],
    [1,2,3],[1,3,2],[2,1,3],[2,3,1],[3,1,2],[3,2,1]]
  for before in snapshots do
    for fresh in snapshots do
      let ordered := observedSelection before fresh
      IO.println s!"order {showList before} {showList fresh} {showList ordered}"
      IO.println s!"owner {showList before} {showList fresh} {(effectsOwner before fresh).getD 0}"
  for valid in [false,true] do
    for project in [false,true] do
      for epoch in [false,true] do
        for rev in [false,true] do
          IO.println s!"guard {valid} {project} {epoch} {rev} {selectionCommit valid project epoch rev}"
