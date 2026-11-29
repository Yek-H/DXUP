util_src = files([
  'util_config.cpp',
  'util_types.cpp',
])

util_lib = static_library('dxup_util',
  util_src,
  include_directories : ['.'],
  pic                 : true,
)

util_dep = declare_dependency(
  link_with           : [util_lib],
  include_directories : ['.'],
)

# Regression tests for configurable sampler mip LOD limits.
sampler_lod_test = executable('sampler_lod_test',
  'sampler_lod_test.cpp',
  dependencies : util_dep,
  install : false,
)
test('sampler-lod-overrides', sampler_lod_test)
