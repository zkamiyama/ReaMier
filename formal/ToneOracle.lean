import Model
open ReaMier

-- Independent Bernstein oracle for the untouched default knots and slopes.
-- Ordinates at the cubic handles expressed in 1/1200 units.
def fixedSegments : List (Int × Int × Int × Int) :=
  [(0,60,96,180), (180,264,460,600), (600,740,936,1020), (1020,1104,1140,1200)]

def main : IO Unit := do
  let divisor : Int := 16
  for (start, a, b, c, d) in fixedSegments.zipIdx.map (fun ((a,b,c,d), i) => (i,a,b,c,d)) do
    for k in [0:17] do
      let t : Int := k
      let f := divisor-t
      let y := toneBlend a b c d (f*f*f) (3*f*f*t) (3*f*t*t) (t*t*t)
      IO.println s!"{start*16+k} 64 {y} {1200*divisor^3}"
