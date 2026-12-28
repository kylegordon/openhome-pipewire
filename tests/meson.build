test_inc = include_directories('../src')

test_audio_ring = executable('test_audio_ring',
  'test_audio_ring.cpp',
  include_directories : test_inc,
  dependencies : [spa_dep],
)
test('audio_ring', test_audio_ring)

test_byte_swap = executable('test_byte_swap',
  'test_byte_swap.cpp',
  include_directories : test_inc,
)
test('byte_swap', test_byte_swap)

test_helpers = executable('test_helpers',
  'test_helpers.cpp',
  include_directories : test_inc,
)
test('helpers', test_helpers)

test_volume_map = executable('test_volume_map',
  'test_volume_map.cpp',
  include_directories : test_inc,
)
test('volume_map', test_volume_map)

test_adapter_select = executable('test_adapter_select',
  'test_adapter_select.cpp',
  include_directories : test_inc,
)
test('adapter_select', test_adapter_select)

test_sink_volume_state = executable('test_sink_volume_state',
  'test_sink_volume_state.cpp',
  include_directories : test_inc,
)
test('sink_volume_state', test_sink_volume_state)

test('no_pipewire', find_program('test_no_pipewire.sh'), args : [daemon])
