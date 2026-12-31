import Model
open ReaMier

def wireTheme : AppearanceTheme → String
  | .follow => "1:follow"
  | .dark => "1:dark"
  | .light => "1:light"

def encBool (value : Bool) : String := if value then "1" else "0"

def main : IO Unit := do
  for raw in ["", "1:follow", "1:dark", "1:light", "2:light", "1:Light", " 1:light", "1:light ", "1:light!", "light", "1:", "1:high-contrast"] do
    for want in [AppearanceTheme.follow, AppearanceTheme.dark, AppearanceTheme.light] do
      IO.println s!"{raw}\t{wireTheme (appearanceRead raw)}\t{wireTheme want}\t{encBool (appearanceChange raw want)}"
