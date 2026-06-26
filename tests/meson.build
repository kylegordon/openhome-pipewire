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
