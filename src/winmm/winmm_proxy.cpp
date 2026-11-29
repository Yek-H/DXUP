#include <windows.h>
#include <d3d11.h>
#include <d3d11on12.h>
#include <dxgi1_6.h>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <mutex>
#include <string>
#include "../util/util_config.h"
#include "../util/util_types.h"

// Deliberately limited to the graphics entry points of this module.
// No injection, system-wide hooks or interception of LoadLibrary/GetProcAddress.
extern "C" {
  decltype(D3D11CreateDevice) dxupWinmmD3D11CreateDevice;
  decltype(D3D11CreateDeviceAndSwapChain) dxupWinmmD3D11CreateDeviceAndSwapChain;
  decltype(D3D11On12CreateDevice) dxupWinmmD3D11On12CreateDevice;
  decltype(CreateDXGIFactory) dxupWinmmCreateDXGIFactory;
  decltype(CreateDXGIFactory1) dxupWinmmCreateDXGIFactory1;
  decltype(CreateDXGIFactory2) dxupWinmmCreateDXGIFactory2;
  HRESULT WINAPI dxupWinmmDXGIDeclareAdapterRemovalSupport();
}

namespace {
  struct NativeExport { const char* name; WORD ordinal; };
  constexpr NativeExport nativeExports[] = {
#include "generated/winmm_exports.inc"
  };
  std::atomic<FARPROC> resolved[std::size(nativeExports)]{};
  std::once_flag graphicsOnce;
  UINT graphicsImports = 0;

  HMODULE selfModule() {
    HMODULE module = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                       GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&selfModule), &module);
    return module;
  }

  // Follow the usual WinMM proxy chain: an explicitly installed plugin,
  // a renamed original, then the Windows system DLL. Resolve full paths
  // relative to this DLL, never the working directory or PATH.
  std::wstring proxyDirectory() {
    std::wstring path(MAX_PATH, L'\0');
    for (;;) {
      const DWORD length = GetModuleFileNameW(selfModule(), path.data(), DWORD(path.size()));
      if (!length)
        return {};
      if (length < path.size()) {
        path.resize(length);
        const auto slash = path.find_last_of(L"\\/");
        return slash == std::wstring::npos ? std::wstring{} : path.substr(0, slash);
      }
      if (path.size() >= 32768)
        return {};
      path.resize(path.size() * 2);
    }
  }

  bool hasNativeExports(HMODULE candidate) {
    if (!candidate || candidate == selfModule())
      return false;
    for (const auto& entry : nativeExports) {
      const auto address = GetProcAddress(candidate,
        entry.name ? entry.name : MAKEINTRESOURCEA(entry.ordinal));
      if (!address)
        return false;
      HMODULE owner = nullptr;
      if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                             GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                             reinterpret_cast<LPCWSTR>(address), &owner) &&
          owner == selfModule())
        return false;
    }
    return true;
  }

  HMODULE nativeWinmm() {
    static HMODULE module = []() -> HMODULE {
      auto tryOriginal = [](const std::wstring& path, DWORD flags, const char* source) -> HMODULE {
        HMODULE candidate = LoadLibraryExW(path.c_str(), nullptr, flags);
        if (!candidate)
          return nullptr;
        if (!hasNativeExports(candidate)) {
          FreeLibrary(candidate);
          dxup::logMessage(dxup::LogLevel::Warn, "DXUP WinMM: rejected incomplete or recursive %s", source);
          return nullptr;
        }
        dxup::logMessage(dxup::LogLevel::Info, "DXUP WinMM: using %s", source);
        return candidate;
      };

      const auto directory = proxyDirectory();
      if (!directory.empty()) {
        const DWORD localFlags = LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32;
        if (auto candidate = tryOriginal(directory + L"\\plugins\\winmm.dll", localFlags, "plugins/winmm.dll"))
          return candidate;
        if (auto candidate = tryOriginal(directory + L"\\winmm-original.dll", localFlags, "winmm-original.dll"))
          return candidate;
      }

      wchar_t systemDirectory[MAX_PATH] = {};
      const UINT length = GetSystemDirectoryW(systemDirectory, MAX_PATH);
      if (!length || length >= MAX_PATH)
        return nullptr;
      return tryOriginal(std::wstring(systemDirectory, length) + L"\\winmm.dll",
        LOAD_LIBRARY_SEARCH_SYSTEM32, "system winmm.dll");
    }();
    return module;
  }

  struct GraphicsImport {
    const char* library;
    const char* name;
    FARPROC function;
  };
  const GraphicsImport graphics[] = {
    {"d3d11.dll", "D3D11CreateDevice", reinterpret_cast<FARPROC>(&dxupWinmmD3D11CreateDevice)},
    {"d3d11.dll", "D3D11CreateDeviceAndSwapChain", reinterpret_cast<FARPROC>(&dxupWinmmD3D11CreateDeviceAndSwapChain)},
    {"d3d11.dll", "D3D11On12CreateDevice", reinterpret_cast<FARPROC>(&dxupWinmmD3D11On12CreateDevice)},
    {"dxgi.dll", "CreateDXGIFactory", reinterpret_cast<FARPROC>(&dxupWinmmCreateDXGIFactory)},
    {"dxgi.dll", "CreateDXGIFactory1", reinterpret_cast<FARPROC>(&dxupWinmmCreateDXGIFactory1)},
    {"dxgi.dll", "CreateDXGIFactory2", reinterpret_cast<FARPROC>(&dxupWinmmCreateDXGIFactory2)},
    {"dxgi.dll", "DXGIDeclareAdapterRemovalSupport", reinterpret_cast<FARPROC>(&dxupWinmmDXGIDeclareAdapterRemovalSupport)},
  };

  // Only the primary executable's ordinary, named D3D11/DXGI imports.
  // Applications using dynamically resolved entry points can explicitly call
  // this DLL's exported graphics APIs instead. Never modify other modules.
  UINT redirectHostGraphicsImports() {
    auto* base = reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));
    if (!base)
      return 0;
    auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0 || dos->e_lfanew > 0x100000)
      return 0;
    auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE ||
        nt->OptionalHeader.NumberOfRvaAndSizes <= IMAGE_DIRECTORY_ENTRY_IMPORT)
      return 0;
    const size_t size = nt->OptionalHeader.SizeOfImage;
    const auto inImage = [size](size_t rva, size_t length) {
      return rva <= size && length <= size - rva;
    };
    const auto stringAt = [&](size_t rva) -> const char* {
      if (!inImage(rva, 1))
        return nullptr;
      auto* value = reinterpret_cast<const char*>(base + rva);
      return std::memchr(value, 0, size - rva) ? value : nullptr;
    };
    const auto dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress || !inImage(dir.VirtualAddress, dir.Size))
      return 0;
    UINT count = 0;
    const auto* imports = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress);
    for (size_t i = 0; i < dir.Size / sizeof(*imports) && imports[i].Name; ++i) {
      const auto& descriptor = imports[i];
      const char* library = stringAt(descriptor.Name);
      if (!library || !descriptor.OriginalFirstThunk || !descriptor.FirstThunk)
        continue;
      if (_stricmp(library, "d3d11.dll") && _stricmp(library, "dxgi.dll"))
        continue;
      for (size_t j = 0; ; ++j) {
        const size_t lookupRva = size_t(descriptor.OriginalFirstThunk) + j * sizeof(IMAGE_THUNK_DATA);
        const size_t iatRva = size_t(descriptor.FirstThunk) + j * sizeof(IMAGE_THUNK_DATA);
        if (!inImage(lookupRva, sizeof(IMAGE_THUNK_DATA)) || !inImage(iatRva, sizeof(IMAGE_THUNK_DATA)))
          break;
        const auto* lookup = reinterpret_cast<const IMAGE_THUNK_DATA*>(base + lookupRva);
        auto* iat = reinterpret_cast<IMAGE_THUNK_DATA*>(base + iatRva);
        if (!lookup->u1.AddressOfData)
          break;
        if (IMAGE_SNAP_BY_ORDINAL(lookup->u1.Ordinal))
          continue;
        const size_t nameRva = size_t(lookup->u1.AddressOfData);
        if (!inImage(nameRva, sizeof(WORD) + 1))
          continue;
        const char* name = stringAt(nameRva + sizeof(WORD));
        if (!name)
          continue;
        for (const auto& entry : graphics) {
          if (_stricmp(library, entry.library) || std::strcmp(name, entry.name))
            continue;
          DWORD protection = 0;
          if (!VirtualProtect(&iat->u1.Function, sizeof(iat->u1.Function), PAGE_READWRITE, &protection))
            break;
          InterlockedExchangePointer(reinterpret_cast<PVOID volatile*>(&iat->u1.Function),
                                     reinterpret_cast<PVOID>(entry.function));
          DWORD old = 0;
          VirtualProtect(&iat->u1.Function, sizeof(iat->u1.Function), protection, &old);
          ++count;
          break;
        }
      }
    }
    return count;
  }
}

extern "C" UINT WINAPI DXUPWinmmInitialize() {
  std::call_once(graphicsOnce, [] {
    // Explicit opt-in only; leave unrelated WinMM applications untouched.
    if (dxup::Config::get().getBool("winmm.redirectStaticImports", false)) {
      graphicsImports = redirectHostGraphicsImports();
      dxup::logMessage(dxup::LogLevel::Info, "DXUP WinMM: redirected %u host graphics imports", graphicsImports);
    }
  });
  return graphicsImports;
}

extern "C" FARPROC __cdecl dxupResolveWinmm(UINT index) {
  if (index >= std::size(nativeExports))
    RaiseFailFastException(nullptr, nullptr, 0);
  auto address = resolved[index].load(std::memory_order_acquire);
  if (address)
    return address;
  const auto& entry = nativeExports[index];
  HMODULE module = nativeWinmm();
  address = module ? GetProcAddress(module, entry.name ? entry.name : MAKEINTRESOURCEA(entry.ordinal)) : nullptr;
  if (!address) {
    dxup::logMessage(dxup::LogLevel::Error, "DXUP WinMM: missing system export %u", unsigned(entry.ordinal));
    RaiseFailFastException(nullptr, nullptr, 0);
  }
  DXUPWinmmInitialize();
  resolved[index].store(address, std::memory_order_release);
  return address;
}
