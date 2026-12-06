"""ProcessEvent vtable index and unique byte signatures for the engine anchors."""
import re, struct, collections
import capstone, pefile
EXE = r"C:\Program Files (x86)\Steam\steamapps\common\TEKKEN 8\Polaris\Binaries\Win64\Polaris-Win64-Shipping.exe"
pe = pefile.PE(EXE, fast_load=True)
img = pe.get_memory_mapped_image(); BASE = pe.OPTIONAL_HEADER.ImageBase
sec = {s.Name.decode().strip(chr(0)): s for s in pe.sections}
T0 = sec[".text"].VirtualAddress; T1 = T0 + sec[".text"].Misc_VirtualSize
R0 = sec[".rdata"].VirtualAddress; R1 = R0 + sec[".rdata"].Misc_VirtualSize
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
PE_FN = 0x31a6970
def is_code(v): return BASE + T0 <= v < BASE + T1
idx = collections.Counter()
target = struct.pack("<Q", BASE + PE_FN)
pos = img.find(target, R0, R1)
while pos != -1:
    if pos % 8 == 0:
        s = pos
        while is_code(struct.unpack_from("<Q", img, s - 8)[0]): s -= 8
        idx[(pos - s) // 8] += 1
    pos = img.find(target, pos + 8, R1)
print("ProcessEvent vtable index (count):", idx.most_common(4))
for i in list(md.disasm(img[PE_FN:PE_FN + 0x60], PE_FN))[:14]:
    print(f"  {i.address:#x} {i.mnemonic} {i.op_str}")
