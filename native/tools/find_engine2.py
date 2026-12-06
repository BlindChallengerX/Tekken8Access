"""ProcessEvent and FMemory::Free search (see find_engine.py)."""
import re, struct, sys, collections
import capstone, pefile
EXE = r"C:\Program Files (x86)\Steam\steamapps\common\TEKKEN 8\Polaris\Binaries\Win64\Polaris-Win64-Shipping.exe"
pe = pefile.PE(EXE, fast_load=True)
img = pe.get_memory_mapped_image()
BASE = pe.OPTIONAL_HEADER.ImageBase
sec = {s.Name.decode().strip(chr(0)): s for s in pe.sections}
T0 = sec[".text"].VirtualAddress; T1 = T0 + sec[".text"].Misc_VirtualSize
R0 = sec[".rdata"].VirtualAddress; R1 = R0 + sec[".rdata"].Misc_VirtualSize
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
GMALLOC = 0x9982840
tb = img[T0:T1]

# --- GMalloc loads (any register) followed by an indirect call/jmp through the vtable
slots = collections.Counter(); examples = {}
for m in re.finditer(rb"[\x48\x4c]\x8b[\x05\x0d\x15\x1d\x25\x2d\x35\x3d]", tb):
    off = m.start(); rva = T0 + off
    disp = struct.unpack_from("<i", tb, off + 3)[0]
    if rva + 7 + disp != GMALLOC: continue
    seq = list(md.disasm(img[rva:rva + 48], rva))[:7]
    s = "; ".join(f"{i.mnemonic} {i.op_str}" for i in seq)
    for jm in re.finditer(r"(jmp|call) qword ptr \[r\w+ \+ (0x[0-9a-f]+)\]", s):
        key = jm.group(1) + " " + jm.group(2); slots[key] += 1; examples.setdefault(key, (rva, s))
print("== GMalloc vtable slot uses")
for k, n in slots.most_common(12):
    print(f"  {k}: {n}   e.g. {examples[k][0]:#x}: {examples[k][1][:200]}")

# --- ProcessEvent: test dword ptr [reg+0xB0], 0x400 (FUNC_Native) ; count per containing function via .pdata
pdata = []
for i in range(0, sec[".pdata"].Misc_VirtualSize, 12):
    b, e, u = struct.unpack_from("<III", img, sec[".pdata"].VirtualAddress + i)
    if b == 0: break
    pdata.append((b, e))
import bisect
starts = [p[0] for p in pdata]
def func_of(rva):
    i = bisect.bisect_right(starts, rva) - 1
    return pdata[i] if i >= 0 and pdata[i][0] <= rva < pdata[i][1] else None
cands = collections.Counter()
for m in re.finditer(rb"\xf7[\x80-\x87]\xb0\x00\x00\x00\x00\x04\x00\x00", tb):
    f = func_of(T0 + m.start())
    if f: cands[f[0]] += 1
print("== functions testing FunctionFlags@0xB0 & FUNC_Native:", len(cands))
# count how often each candidate's address appears as a pointer in .rdata (vtables)
rd = img[R0:R1]
ptr_counts = {}
for f in cands:
    ptr_counts[f] = rd.count(struct.pack("<Q", BASE + f))
for f, c in sorted(ptr_counts.items(), key=lambda x: -x[1])[:10]:
    # find first vtable slot index: locate a pointer, walk back to vtable start is hard; report count
    print(f"  {f:#x}: native-tests={cands[f]} rdata-refs={c}")
