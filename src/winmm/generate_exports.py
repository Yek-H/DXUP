"""Generate WinMM export parity and ABI-preserving forwarding stubs from the target Windows DLL."""
import argparse
from pathlib import Path
import os
import re
import pefile

GRAPHICS = [
    ("D3D11CreateDevice", "dxupWinmmD3D11CreateDevice", 40),
    ("D3D11CreateDeviceAndSwapChain", "dxupWinmmD3D11CreateDeviceAndSwapChain", 48),
    ("D3D11On12CreateDevice", "dxupWinmmD3D11On12CreateDevice", 40),
    ("CreateDXGIFactory", "dxupWinmmCreateDXGIFactory", 8),
    ("CreateDXGIFactory1", "dxupWinmmCreateDXGIFactory1", 8),
    ("CreateDXGIFactory2", "dxupWinmmCreateDXGIFactory2", 12),
    ("DXGIDeclareAdapterRemovalSupport", "dxupWinmmDXGIDeclareAdapterRemovalSupport", 0),
    ("DXUPWinmmInitialize", "DXUPWinmmInitialize", 0),
]


def system_dll(arch):
    return Path(os.environ["SystemRoot"]) / ("System32" if arch == "x64" else "SysWOW64") / "winmm.dll"


def exports(path, arch):
    with pefile.PE(str(path), fast_load=True) as pe:
        expected = 0x8664 if arch == "x64" else 0x14C
        if pe.FILE_HEADER.Machine != expected:
            raise ValueError(f"Unexpected PE architecture: {path}")
        pe.parse_data_directories(directories=[pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_EXPORT"]])
        return [(s.ordinal, s.name.decode("ascii") if s.name else None)
                for s in pe.DIRECTORY_ENTRY_EXPORT.symbols]


def generate(arch, target):
    entries = sorted(exports(system_dll(arch), arch), key=lambda e: (e[0], e[1] or ""))
    if not entries or len({ordinal for ordinal, _ in entries}) != len(entries):
        raise ValueError("Unexpected empty or aliased system WinMM export table")
    target.mkdir(parents=True, exist_ok=True)
    definition = ["LIBRARY winmm", "EXPORTS"]
    table = []
    asm = ["EXTERN dxupResolveWinmm:PROC", ".code"] if arch == "x64" else [
        ".686p", ".model flat, C", "EXTERN dxupResolveWinmm:PROC", ".code"]
    for idx, (ordinal, name) in enumerate(entries):
        if name and not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_@$?]*", name):
            raise ValueError(f"Unexpected export name {name!r}")
        thunk = f"dxupWinmmThunk{idx}"
        alias = thunk if arch == "x64" else "_" + thunk
        if name:
            definition.append(f"  {name}={alias} @{ordinal}")
            table.append(f'  {{ "{name}", {ordinal} }},')
        else:
            definition.append(f"  winmmOrdinal{ordinal}={alias} @{ordinal} NONAME")
            table.append(f"  {{ nullptr, {ordinal} }},")
        if arch == "x64":
            asm += [
                f"PUBLIC {thunk}", f"{thunk} PROC FRAME",
                "  sub rsp, 88h", "  .allocstack 88h", "  .endprolog",
                "  mov [rsp+20h], rcx", "  mov [rsp+28h], rdx",
                "  mov [rsp+30h], r8", "  mov [rsp+38h], r9",
                "  movdqu xmmword ptr [rsp+40h], xmm0",
                "  movdqu xmmword ptr [rsp+50h], xmm1",
                "  movdqu xmmword ptr [rsp+60h], xmm2",
                "  movdqu xmmword ptr [rsp+70h], xmm3",
                f"  mov ecx, {idx}", "  call dxupResolveWinmm", "  mov r11, rax",
                "  mov rcx, [rsp+20h]", "  mov rdx, [rsp+28h]",
                "  mov r8, [rsp+30h]", "  mov r9, [rsp+38h]",
                "  movdqu xmm0, xmmword ptr [rsp+40h]",
                "  movdqu xmm1, xmmword ptr [rsp+50h]",
                "  movdqu xmm2, xmmword ptr [rsp+60h]",
                "  movdqu xmm3, xmmword ptr [rsp+70h]",
                "  add rsp, 88h", "  jmp r11", f"{thunk} ENDP",
            ]
        else:
            asm += [
                f"PUBLIC {thunk}", f"{thunk} PROC",
                "  pushfd", "  pushad", f"  push {idx}",
                "  call dxupResolveWinmm", "  add esp, 4",
                "  mov [esp+28], eax", "  popad", "  popfd",
                "  jmp eax", f"{thunk} ENDP",
            ]
    asm.append("END")
    for name, internal, stack in GRAPHICS:
        symbol = internal if arch == "x64" else f"_{internal}@{stack}"
        definition.append(f"  {name}={symbol}")
    for name, content in (
        ("winmm.def", definition), ("winmm_thunks.asm", asm), ("winmm_exports.inc", table)
    ):
        (target / name).write_text("\n".join(content) + "\n", encoding="ascii")
    print(f"Generated {len(entries)} native WinMM exports and {len(GRAPHICS)} graphics/control exports ({arch})")


def verify(arch, proxy):
    native = set(exports(system_dll(arch), arch))
    actual = set(exports(proxy, arch))
    missing = native - actual
    if missing:
        raise SystemExit(f"Missing native WinMM exports: {sorted(missing, key=str)}")
    names = {name for _, name in actual}
    for name, _, _ in GRAPHICS:
        if name not in names:
            raise SystemExit(f"Missing DXUP export: {name}")
    print(f"Verified {len(native)} system WinMM exports and all DXUP entry points")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--arch", choices=["x64", "x86"], required=True)
    parser.add_argument("--output", type=Path, default=Path(__file__).parent / "generated")
    parser.add_argument("--verify", type=Path)
    args = parser.parse_args()
    if args.verify:
        verify(args.arch, args.verify)
    else:
        generate(args.arch, args.output)
