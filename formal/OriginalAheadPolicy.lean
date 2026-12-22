-- SPDX-License-Identifier: GPL-3.0-or-later
-- Decision only: selection never certifies a frame or changes exact PTS.
import Std
def cursorRoom (resident used add limit : Nat) : Bool :=
  decide (resident < 8) && decide (used ≤ limit) && decide (add ≤ limit-used)
def distantSpare (opt : Bool) (number quarterSeconds : Nat) (room : Bool) : Bool :=
  opt && number == 1 && decide (quarterSeconds ≥ 8) && room

theorem cursor_room_bounded (n used add limit : Nat) (h : cursorRoom n used add limit = true) :
    n+1 ≤ 8 ∧ used+add ≤ limit := by
  simp [cursorRoom] at h
  omega

theorem distant_disabled (n d : Nat) (room : Bool) : distantSpare false n d room = false := by rfl
theorem distant_no_third (opt room : Bool) (d : Nat) : distantSpare opt 2 d room = false := by
  simp [distantSpare]
theorem distant_no_eviction (opt : Bool) (n d : Nat) : distantSpare opt n d false = false := by
  simp [distantSpare]
theorem distant_near_no_split (opt room : Bool) (n d : Nat) (h : d < 8) :
    distantSpare opt n d room = false := by
  have h' : ¬ 8 ≤ d := by omega
  simp [distantSpare, h']

def bit (b : Bool) : Nat := if b then 1 else 0
def main : IO Unit := do
  for n in [:10] do
    for used in [:8] do
      for add in [:8] do
        IO.println s!"r {n} {used} {add} 7 {bit (cursorRoom n used add 7)}"
  for opt in [false,true] do
    for n in [:4] do
      for d in [:14] do
        for room in [false,true] do
          IO.println s!"d {bit opt} {n} {d} {bit room} {bit (distantSpare opt n d room)}"
