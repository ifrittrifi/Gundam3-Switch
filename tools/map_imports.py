#!/usr/bin/env python3
"""Map XEX imports to runtime subsystems and count direct call sites.

Input : imports.tsv (from tools/xex_dump.cpp) and image.bin (same tool).
Output: docs/analysis/IMPORTS.md-style markdown on stdout, and a TSV with --tsv.
Categories are assigned by name rules (a classification aid, not proof of behaviour).
Call sites = direct `bl`/`b` to the import thunk inside .text; indirect calls through
function pointers are not counted, so 0 does not prove an import is unused.
"""
import csv, re, struct, sys, collections, argparse

IMG_BASE, T0, TSIZE = 0x82000000, 0x82100000, 0x4E3D0C
RULES = [
    ("Video / GPU (Vd*)", r"^(Vd|XGetVideoMode|XGetAVPack)"),
    ("Audio / voice", r"^(XAudio|XMA|XamVoice)"),
    ("Network", r"^(NetDll_|XNetLogon)"),
    ("Input", r"^XamInput"),
    ("System UI dialogs", r"^XamShow"),
    ("User / profile / Live", r"^(XamUser|XamSession)"),
    ("Notifications", r"^(XNotify|XamNotify)"),
    ("Storage / content / files", r"^(XamContent|XamEnumerate|Stfs|Io|ObCreateSymbolicLink|ObDeleteSymbolicLink|NtCreateFile|NtOpenFile|NtReadFile|NtWriteFile|NtQueryDirectoryFile|NtQueryFullAttributesFile|NtQueryInformationFile|NtSetInformationFile|NtQueryVolumeInformationFile|NtFlushBuffersFile|NtDeviceIoControlFile)"),
    ("Memory", r"^(Mm|NtAllocateVirtualMemory|NtFreeVirtualMemory|NtQueryVirtualMemory|ExAllocatePool|ExFreePool|XamAlloc|XamFree)"),
    ("Exceptions / debug / halt", r"^(__C_specific_handler|RtlRaiseException|RtlUnwind|Dbg|KeBugCheck|HalReturn)"),
    ("Threads / sync / objects", r"^(Ke|Kf|NtClose|NtDuplicateObject|NtCreate(Event|Semaphore|Timer)|NtSetEvent|NtClearEvent|NtReleaseSemaphore|NtResumeThread|NtSuspendThread|NtSetTimerEx|NtCancelTimer|NtWait|Ob|ExCreateThread|ExTerminateThread|ExSemaphoreObjectType|ExThreadObjectType|Rtl.*CriticalSection|XamTask)"),
    ("Executable / system info / crypto", r"^(Xex|RtlImageXexHeaderField|XamLoader|XamGet|XboxKrnlVersion|XboxHardwareInfo|ExGetXConfigSetting|ExLoadedCommandLine|ExRegisterTitleTerminateNotification|XGet|XeCrypt|XeKeys|XMsg)"),
    ("Strings / CRT / time", r"^(Rtl|sprintf|_snprintf|_vsnprintf)"),
]

def classify(name):
    n = name.replace("__imp__", "")
    for cat, rx in RULES:
        if re.search(rx, n): return cat
    return "Other"

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("imports"); ap.add_argument("image"); ap.add_argument("--tsv")
    a = ap.parse_args()
    d = open(a.image, "rb").read()
    calls = collections.Counter()
    for addr in range(T0, T0 + TSIZE, 4):
        x = struct.unpack(">I", d[addr - IMG_BASE:addr - IMG_BASE + 4])[0]
        if x >> 26 == 18 and not x & 2:
            off = x & 0x03FFFFFC
            if off & 0x02000000: off -= 0x04000000
            calls[(addr + off) & 0xFFFFFFFF] += 1
    fun, var = {}, {}
    for r in csv.DictReader(open(a.imports), delimiter="\t"):
        key = (r["library"], int(r["ordinal"]))
        th = int(r["thunk"], 16)
        (fun if r["type"] == "1" else var).setdefault(key, (r["name"], th, r["ordinal"]))
    items = []
    for key in sorted(set(fun) | set(var)):
        name, th, ordn = fun.get(key) or var[key]
        kind = "function" if key in fun else "variable"
        items.append((classify(name), key[0], name.replace("__imp__", ""), int(ordn), kind, calls[th] if key in fun else 0))
    if a.tsv:
        with open(a.tsv, "w") as f:
            f.write("category\tlibrary\tname\tordinal\tkind\tdirect_call_sites\n")
            for it in sorted(items): f.write("\t".join(map(str, it)) + "\n")
    bycat = collections.defaultdict(list)
    for it in items: bycat[it[0]].append(it)
    out = []
    out.append("| Subsystem | Imports | Direct call sites |\n|---|---:|---:|")
    for cat in sorted(bycat, key=lambda c: -sum(i[5] for i in bycat[c])):
        out.append("| %s | %d | %d |" % (cat, len(bycat[cat]), sum(i[5] for i in bycat[cat])))
    out.append("| **Total** | **%d** | **%d** |\n" % (len(items), sum(i[5] for i in items)))
    for cat in sorted(bycat, key=lambda c: -sum(i[5] for i in bycat[c])):
        out.append("### %s\n\n| Import | Library | Kind | Call sites |\n|---|---|---|---:|" % cat)
        for _, lib, name, _o, kind, n in sorted(bycat[cat], key=lambda i: (-i[5], i[2])):
            out.append("| `%s` | %s | %s | %d |" % (name, lib, kind, n))
        out.append("")
    print("\n".join(out))

if __name__ == "__main__":
    main()
