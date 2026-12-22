import Model
open ReaMier

def main : IO Unit := do
  for scope in [false, true] do
    for visible in [false, true] do
      for requested in [false, true] do
        IO.println s!"activate {scope} {visible} {requested} {effectCatalogActivation scope visible requested}"
  for w in [0, 17, 18, 62, 211, 439] do
    IO.println s!"textRight {w} {effectChoiceTextRight w}"
