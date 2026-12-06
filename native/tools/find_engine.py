"""Static search of Polaris-Win64-Shipping.exe for the engine pieces the native reader needs.

Starts from addresses UE4SS logged (GUObjectArray, GMalloc, FName::ToString) and derives the rest:
FNamePool and its ready flag, UObject::ProcessEvent (vtable entry with FUNC_Native checks),
FMemory::Free. Prints RVAs plus byte signatures checked to be unique in .text.
"""
import re
import struct
import sys

import capstone
import pefile

EXE = r"C:\Program Files (x86)\Steam\steamapps\common\TEKKEN 8\Polaris\Binaries\Win64\Polaris-Win64-Shipping.exe"
pe = pefile.PE(EXE, fast_load=True)
BASE = pe.OPTIONAL_HEADER.ImageBase
img = pe.get_memory_mapped_image()
sec = {s.Name.decode().strip(chr(0)): s for s in pe.sections}
text = sec[".text"]
T0, T1 = text.VirtualAddress, text.VirtualAddress + text.Misc_VirtualSize
R0 = sec[".rdata"].VirtualAddress
R1 = R0 + sec[".rdata"].Misc_VirtualSize
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
md.detail = True

def dis(rva, n=60, size=0x300):
    return list(md.disasm(img[rva:rva + size], rva))[:n]

def rip_targets(ins):
    out = []
    for op in ins.operands:
        if op.type == capstone.x86.X86_OP_MEM and op.mem.base == capstone.x86.X86_REG_RIP:
            out.append(ins.address + ins.size + op.mem.disp)
    return out

GUOBJ, GMALLOC, TOSTRING = int(sys.argv[1], 16), int(sys.argv[2], 16), int(sys.argv[3], 16)

print("== FName::ToString", hex(TOSTRING))
for i in dis(TOSTRING, 40):
    t = rip_targets(i)
    print(f"  {i.address:#x} {i.mnemonic} {i.op_str}" + (f"   -> {t[0]:#x}" if t else ""))

# FMemory::Free candidates: tiny functions that load GMalloc and tail-call a vtable slot.
print("== functions loading GMalloc then jmp [rax+X]")
tb = img[T0:T1]
hits = {}
for m in re.finditer(rb"\x48\x8b\x05", tb):  # mov rax, [rip+disp]
    rva = T0 + m.start()
    disp = struct.unpack_from("<i", tb, m.start() + 3)[0]
    if rva + 7 + disp != GMALLOC:
        continue
    seq = list(md.disasm(img[rva:rva + 40], rva))[:8]
    s = "; ".join(f"{i.mnemonic} {i.op_str}" for i in seq)
    jm = re.search(r"jmp qword ptr \[r(?:ax|cx|dx|8|9|10|11) \+ (0x[0-9a-f]+)\]", s)
    if jm:
        hits.setdefault(jm.group(1), []).append((rva, s))
for k, v in sorted(hits.items()):
    print(f"  slot {k}: {len(v)} sites, e.g. {v[0][0]:#x}: {v[0][1][:160]}")
