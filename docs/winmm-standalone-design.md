# Standalone WinMM design

Goal: a Release DLL containing the existing DXUP D3D11 and DXGI implementations, with the original WinMM interface forwarded to Windows. This avoids shipping separate DXUP graphics DLLs.

The opt-in compatibility path changes only the main application's ordinary, named D3D11 and DXGI imports after its first WinMM call. It does not modify other modules, intercept dynamic library lookup, inject into processes, or attempt to evade loader restrictions. Explicit graphics exports are available for a cooperative host. Normal builds are unchanged.

Build generation reads the native target-architecture WinMM export table, emits MASM forwarding stubs and an export definition, then Meson links a combined target. CI builds x64 and x86 Release binaries, runs sampler regression tests, compares all system exports, and tests multimedia forwarding plus graphics integration in a controlled executable. A successful job publishes the standalone DLL with sample configuration, license, and checksums.
