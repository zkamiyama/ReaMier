-- SPDX-License-Identifier: GPL-3.0-or-later
import Model
open ReaMier
def bit (v : Bool) : Nat := if v then 1 else 0
def main : IO Unit := do
  for spent in [0, 1, 15, 31, 64, 128] do
    for allocation in [0, 1, 15, 32, 64] do
      for slots in [0, 1, 7, 8, 9] do
        for accepted in [false, true] do
          for playing in [false, true] do
            for pending in [false, true] do
              IO.println s!"a {spent} {allocation} {slots} {bit accepted} {bit playing} {bit pending} {bit (viewerRamAdmit spent allocation 64 32 slots 8 accepted playing pending)}"
  for same in [false,true] do
    for signaled in [false,true] do
      for retained in [false,true] do
        IO.println s!"p {bit same} {bit signaled} {bit retained} {bit (viewerRamPublish same signaled retained)}"
  for submitted in [false, true] do
    for same in [false, true] do
      IO.println s!"r {bit submitted} {bit same} {bit (viewerRamRetireSource submitted same)}"
