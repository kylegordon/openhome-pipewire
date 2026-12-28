daemon_sources = files(
  'main.cpp',
  'Controller.cpp',
  'SenderPump.cpp',
  'ohnet/OhNetRuntime.cpp',
  'ohnet/SongcastSender.cpp',
  'pipewire/PipeWireRuntime.cpp',
  'pipewire/SinkNode.cpp',
)

daemon_inc = include_directories('.')

daemon = executable('openhome-pipewire',
  daemon_sources,
  songcast_sources,
  include_directories : daemon_inc,
  dependencies : [pipewire_dep, spa_dep, openhome_dep],
  install : true,
)
