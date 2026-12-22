import Model

-- Independent exact two-anchor transfer, preserving the conventional graph
-- orientation: normalized input alpha across X, adjusted alpha across Y.
def main : IO Unit := do
  for x in [0:65] do
    IO.println s!"{x} 64 {128 + 6*x} 640"
