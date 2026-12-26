-- SPDX-License-Identifier: GPL-3.0-or-later
import Model
open ReaMier
def bit (b : Bool) := if b then 1 else 0
def main : IO Unit := do
  for heap in [0,8,64,128,256,512,1024,2048,8192,16384] do
    for request in [0,32,256,1024,4096] do
      for dedicated in [false,true] do
        for reported in [0,128,512,1024,4096,8192] do
          let hard := heapStaticCap heap request dedicated
          let soft := heapOptionalCap hard heap reported false
          IO.println s!"{heap} {request} {bit dedicated} {reported} {hard} {soft}"
