"""Print the sections of a PE file and disassemble the start of code at given RVAs."""
import sys

import capstone
import pefile

pe = pefile.PE(sys.argv[1], fast_load=True)
print("image base", hex(pe.OPTIONAL_HEADER.ImageBase), "size", hex(pe.OPTIONAL_HEADER.SizeOfImage))
for s in pe.sections:
    name = s.Name.decode(errors="replace").strip(chr(0))
    print(f"{name:10} rva={s.VirtualAddress:#010x} vsize={s.Misc_VirtualSize:#010x} "
          f"raw={s.SizeOfRawData:#010x} ch={s.Characteristics:#x}")
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
for rva in [int(a, 16) for a in sys.argv[2:]]:
    data = pe.get_data(rva, 64)
    print(f"--- {rva:#x}: {data[:24].hex(' ')}")
    for i in list(md.disasm(data, rva))[:10]:
        print(f"   {i.address:#x} {i.mnemonic} {i.op_str}")
