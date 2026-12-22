import Lean

namespace ReaMier.ProjectPanel

-- A cancelled/unknown menu action maps to 0. Exactly 1..7 are supported.
def sortCommand (choice : Nat) : Nat := if choice ≤ 7 then choice else 0

theorem cancel_unchanged : sortCommand 0 = 0 := by decide
theorem sort_unknown (choice : Nat) (h : 7 < choice) : sortCommand choice = 0 := by
  simp [sortCommand, Nat.not_le.mpr h]
theorem sort_supported (choice : Nat) (h : choice ≤ 7) : sortCommand choice = choice := by
  simp [sortCommand, h]

-- A clicked folder targets that specific folder, never its parent or Root.
-- A footer/toolbar action has no clicked row and targets current (0 = Root).
def folderParent (current clicked : Nat) (folder : Bool) : Nat :=
  if folder && clicked != 0 then clicked else current

theorem footer_targets_current (current : Nat) : folderParent current 0 true = current := by
  simp [folderParent]
theorem file_does_not_override (current clicked : Nat) :
    folderParent current clicked false = current := by simp [folderParent]
theorem context_targets_folder (current clicked : Nat) (h : clicked ≠ 0) :
    folderParent current clicked true = clicked := by simp [folderParent, h]

end ReaMier.ProjectPanel

open ReaMier.ProjectPanel in
def main : IO Unit := do
  for n in [:14] do IO.println s!"sort {n} {sortCommand n}"
  for current in [:5] do
    for clicked in [:5] do
      for folder in [false,true] do
        IO.println s!"folder {current} {if folder then 1 else 0} {clicked} {folderParent current clicked folder}"
