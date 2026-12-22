import Model

open ReaMier

def main : IO Unit := do
  for n in ([-721,-720,-359,-270,-181,-180,-179,-91,-90,-89,-1,0,1,89,90,
      91,179,180,181,269,270,271,359,360,361,720,721] : List Int) do
    IO.println s!"{n} {gradientReverse n}"
