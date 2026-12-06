"""Make byte signatures for the native reader's engine anchors and check each is unique in .text.

Data anchors (GUObjectArray, FNamePool, GMalloc) are found through an instruction that references
them with a RIP-relative operand; the signature covers that instruction plus neighbours with every
RIP displacement and rel32 call target wildcarded. Function anchors use the function's first bytes.
Prints C++ table rows: name, pattern, offset of the disp32 (or -1 for a function start).
"""
import re, struct, sys
import capstone, pefile
EXE = r"C:\Program Files (x86)\Steam\steamapps\common\TEKKEN 8\Polaris\Binaries\Win64\Polaris-Win64-Shipping.exe"
pe = pefile.PE(EXE, fast_load=True)
img = pe.get_memory_mapped_image()
sec = {s.Name.decode().strip(chr(0)): s for s in pe.sections}
T0 = sec[".text"].VirtualAddress; T1 = T0 + sec[".text"].Misc_VirtualSize
tb = bytes(img[T0:T1])
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64); md.detail = True

def masked(rva, length):
    """Bytes from rva with RIP disps / rel32 branch targets masked (None)."""
    out = []
    for ins in md.disasm(img[rva:rva + length + 16], rva):
        b = list(ins.bytes)
        mask = [False] * len(b)
        dsp = ins.disp_offset if ins.disp_size == 4 else 0
        rip = any(op.type == capstone.x86.X86_OP_MEM and op.mem.base == capstone.x86.X86_REG_RIP for op in ins.operands)
        if rip and dsp:
            for k in range(dsp, dsp + 4): mask[k] = True
        if ins.mnemonic in ("call", "jmp") or ins.mnemonic.startswith("j"):
            if ins.imm_size == 4:
                for k in range(ins.imm_offset, ins.imm_offset + 4): mask[k] = True
        out += [None if m else v for v, m in zip(b, mask)]
        if len(out) >= length: break
    return out[:length]

def regex(pat):
    return re.compile(b"".join(b"." if v is None else re.escape(bytes([v])) for v in pat), re.S)

def count(pat):
    return len(regex(pat).findall(tb, 0)) if True else 0

def to_text(pat):
    return " ".join("??" if v is None else f"{v:02X}" for v in pat)

def xrefs(target):
    res = []
    for ins_start in range(0, len(tb) - 7):
        pass
    return res

def find_xrefs(target, limit=60):
    """Scan for 4-byte RIP displacements that resolve to target (cheap: check every offset)."""
    found = []
    view = memoryview(tb)
    # disp at offset o resolves as T0+o+4+disp (for instructions whose disp is the last 4 bytes)
    for o in range(len(tb) - 4):
        d = struct.unpack_from("<i", tb, o)[0]
        if T0 + o + 4 + d == target:
            found.append(T0 + o)
            if len(found) >= limit: break
    return found

def data_sig(name, target):
    import numpy as np
    arr = np.frombuffer(tb, dtype=np.uint8)
    # vectorised disp search: disp[o] = int32 at o ; T0+o+4+disp == target
    d = np.ndarray(shape=(len(tb) - 3,), dtype="<i4", buffer=tb, offset=0, strides=(1,)) if False else None
    n = len(tb) - 4
    a = arr[:n].astype(np.int64) | (arr[1:n+1].astype(np.int64) << 8) | (arr[2:n+2].astype(np.int64) << 16) | (arr[3:n+3].astype(np.int64) << 24)
    a = np.where(a >= 2**31, a - 2**32, a)
    offs = np.nonzero(T0 + np.arange(n) + 4 + a == target)[0][:40]
    for o in offs:
        disp_rva = T0 + int(o)
        # find instruction start: try 2..4 bytes before disp
        for back in (3, 2, 4):
            start = disp_rva - back
            ins = next(md.disasm(img[start:start + 16], start), None)
            if ins and ins.disp_size == 4 and start + ins.disp_offset == disp_rva:
                break
        else:
            continue
        for length in (16, 20, 24, 28, 32):
            pat = masked(start, length)
            if count(pat) == 1:
                print(f'    {{"{name}", "{to_text(pat)}", {disp_rva - start}}},  // rva {start:#x}')
                return
    print(f"    // {name}: no unique signature found")

def func_sig(name, rva):
    for length in (24, 32, 40, 48, 64):
        pat = masked(rva, length)
        if count(pat) == 1:
            print(f'    {{"{name}", "{to_text(pat)}", -1}},  // rva {rva:#x}')
            return
    print(f"    // {name}: no unique signature")

import os
if os.environ.get("ONLY_PLSF"):
    func_sig("ProcessLocalScriptFunction", 0x31A6E60); raise SystemExit
data_sig("GUObjectArray", 0x9A62420)
data_sig("FNamePool", 0x99bc380)
data_sig("GMalloc", 0x9982840)
func_sig("ProcessEvent", 0x31a6970)
func_sig("ProcessLocalScriptFunction", 0x31A6E60)
