import Lean
import Model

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

def folderExpansion (prior global clicked opening : Bool) : Bool :=
  if global || clicked then opening else prior

theorem global_expansion (prior clicked opening : Bool) :
    folderExpansion prior true clicked opening = opening := by simp [folderExpansion]
theorem local_preserves_other (prior opening : Bool) :
    folderExpansion prior false false opening = prior := by simp [folderExpansion]

def childVisible (parentVisible openFolder : Bool) : Bool := parentVisible && openFolder
theorem collapsed_child_hidden (v : Bool) : childVisible v false = false := by simp [childVisible]
theorem hidden_child_never_leaks (o : Bool) : childVisible false o = false := by simp [childVisible]

end ReaMier.ProjectPanel

open ReaMier.ProjectPanel in
def main : IO Unit := do
  for sound in [false,true] do
    for path in [false,true] do
      for quarter in [false,true] do
        for known in [false,true] do
          let add := ReaMier.discoverSound sound path quarter known
          IO.println s!"sound {if sound then 1 else 0} {if path then 1 else 0} {if quarter then 1 else 0} {if known then 1 else 0} {if add then 1 else 0}"
  for n in [:14] do IO.println s!"sort {n} {sortCommand n}"
  for current in [:5] do
    for clicked in [:5] do
      for folder in [false,true] do
        IO.println s!"folder {current} {if folder then 1 else 0} {clicked} {folderParent current clicked folder}"
  for p in [false,true] do
    for g in [false,true] do
      IO.println s!"visible {if p then 1 else 0} {if g then 1 else 0} {if childVisible p g then 1 else 0}"
      for c in [false,true] do
        for o in [false,true] do
          IO.println s!"disclosure {if p then 1 else 0} {if g then 1 else 0} {if c then 1 else 0} {if o then 1 else 0} {if folderExpansion p g c o then 1 else 0}"
