"""Disassemble functions of GameAssembly.dll by RVA.

Usage: python tools/disasm.py <path-to-GameAssembly.dll> 0x1234[:count] ...
"""
import sys

import capstone
import pefile

pe = pefile.PE(sys.argv[1], fast_load=True)
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
for arg in sys.argv[2:]:
    rva = int(arg.split(":")[0], 16)
    n = int(arg.split(":")[1]) if ":" in arg else 40
    print("---", arg)
    for i, ins in enumerate(md.disasm(pe.get_data(rva, n * 8), rva)):
        print(hex(ins.address), ins.mnemonic, ins.op_str)
        if ins.mnemonic in ("ret", "int3") or i + 1 >= n:
            break
