import Model
open ReaMier

-- Use scaled integer affine controls expressed as endpoint ordinates: the
-- two-point cubic reduces to a line. Compose the noncommuting master (.2… .9)
-- and red (.1… .6) in that order and emit exact rational expectations.
def main : IO Unit := do
  for i in [0:65] do
    let x : Int := i
    let master (x : Int) := 2*64 + 7*x
    let red (a : Int) := 640 + 5*a
    let both := toneCompose master red x
    IO.println s!"{x} 64 {master x} 640 {both} 6400"
