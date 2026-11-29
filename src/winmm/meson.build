arch = get_option('winmm_arch')
assembler = find_program(arch == 'x64' ? 'ml64' : 'ml')
asm_args = ['/nologo', '/c']
if arch == 'x86'
  asm_args += ['/safeseh']
endif

winmm_thunks = custom_target('winmm-thunks',
  input : 'generated/winmm_thunks.asm',
  output : 'winmm_thunks.obj',
  command : [assembler] + asm_args + ['/Fo@OUTPUT@', '@INPUT@'],
)

winmm_dll = shared_library('winmm',
  d3d11_src,
  files('../d3d11/dxgi_main.cpp', 'winmm_proxy.cpp'),
  dxup_version_rc.get('winmm.dll', []),
  objects : [winmm_thunks],
  cpp_args : ['-DDXUP_STANDALONE_WINMM'],
  dependencies : d3d11_deps,
  include_directories : ['.', '..'],
  vs_module_defs : 'generated/winmm.def',
  name_prefix : '',
  install : true,
)

winmm_test = executable('winmm_smoke_test',
  'winmm_smoke_test.cpp',
  dependencies : [cpp.find_library('winmm'), d3d11_dep, dxgi_dep],
  install : false,
)
test('winmm-standalone', winmm_test, depends : winmm_dll,
  env : ['DXUP_CONFIG_FILE=' + (meson.current_source_dir() / 'winmm-test.conf')],
)
# Keep graphics/device validation distinct from the export-only smoke test.
test('winmm-graphics-device', winmm_test, args : ['--device'],
  depends : winmm_dll, timeout : 120,
  env : ['DXUP_CONFIG_FILE=' + (meson.current_source_dir() / 'winmm-test.conf')],
)
