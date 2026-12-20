# SPDX-License-Identifier: GPL-3.0-or-later
import ctypes
import os
import sys
from pathlib import Path

dll = Path(sys.argv[1]).resolve(strict=True)
os.environ['PATH'] = str(Path(os.environ['SystemRoot']) / 'System32')
kernel = ctypes.WinDLL('kernel32')
kernel.GetModuleHandleW.restype = ctypes.c_void_p
for name in ('vulkan-1.dll','reamier_vk_loader.dll','reamier_lvp.dll'):
    assert not kernel.GetModuleHandleW(name)
plugin = ctypes.WinDLL(str(dll), winmode=0x900)
for name in ('vulkan-1.dll','reamier_vk_loader.dll','reamier_lvp.dll'):
    assert not kernel.GetModuleHandleW(name)
print("Loaded extension with no Vulkan modules:",dll)
