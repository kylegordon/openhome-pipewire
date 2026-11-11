project('openhome-pipewire', 'cpp',
  version : '0.2.2',
  license : 'BSD-2-Clause',
  meson_version : '>=1.0.0',
  default_options : [
    'cpp_std=c++17',
    'warning_level=1',
    'b_ndebug=if-release',
  ],
)

cc = meson.get_compiler('cpp')

add_project_arguments(
  '-DOHP_VERSION="' + meson.project_version() + '"',
  language : 'cpp',
)

threads_dep  = dependency('threads')
pipewire_dep = dependency('libpipewire-0.3', version : '>=1.0')
spa_dep      = dependency('libspa-0.2')

# ---------------------------------------------------------------------------
# OpenHome (ohNet + ohNetGenerated + the Songcast sender sources).
#
# The submodules are built ahead of time by scripts/build-openhome.sh into
# static archives + a Build/Include header tree (see that script / the Makefile
# target `make openhome`). We link the archives directly and compile the few
# Songcast sender .cpp files into the daemon.
# ---------------------------------------------------------------------------
tp        = meson.project_source_root() / 'third_party'
ohnet_rel = tp / 'ohNet' / 'Build' / 'Obj' / 'Posix' / 'Release'
ohgen_rel = tp / 'ohNetGenerated' / 'Build' / 'Obj' / 'Posix' / 'Release'

# Fail early with a clear message if the OpenHome libs aren't built yet.
fs = import('fs')
foreach lib : [
  ohnet_rel / 'libohNetCore.a',
  ohgen_rel / 'libohNetGeneratedDevices.a',
  ohgen_rel / 'libohNetGeneratedProxies.a',
]
  if not fs.exists(lib)
    error('OpenHome lib missing: ' + lib + '. Run "make openhome" (or scripts/build-openhome.sh --force) first.')
  endif
endforeach

openhome_inc = include_directories(
  'third_party/ohNet/Build/Include',
  'third_party/ohNetGenerated/Build/Include',
  'third_party/ohSongcast',
)

# ohNet's static archives have circular references; wrap them in a link group.
# We take the Av service bindings from ohNetGenerated (it has the Receiver
# control proxy that ohNet lacks) and core from ohNet.
openhome_link_args = [
  '-Wl,--start-group',
  ohnet_rel / 'libohNetCore.a',
  ohgen_rel / 'libohNetGeneratedDevices.a',
  ohgen_rel / 'libohNetGeneratedProxies.a',
  '-Wl,--end-group',
]

# ohNet public headers select endianness / tracing via these defines (matches
# the submodules' own cflags_base on a little-endian Posix target).
openhome_defines = [
  '-DDEFINE_LITTLE_ENDIAN',
  '-DDEFINE_TRACE',
]

openhome_dep = declare_dependency(
  include_directories : openhome_inc,
  compile_args : openhome_defines,
  link_args : openhome_link_args,
  dependencies : [threads_dep],
)

# Songcast sender sources compiled straight into the daemon.
songcast_sources = files(
  'third_party/ohSongcast/OhmSender.cpp',
  'third_party/ohSongcast/OhmMsg.cpp',
  'third_party/ohSongcast/Ohm.cpp',
  'third_party/ohSongcast/OhmSocket.cpp',
)

subdir('src')
subdir('tests')

# systemd user unit (it's a PipeWire client, so it runs in the user session).
install_data(
  'data/openhome-pipewire.service',
  install_dir : get_option('prefix') / 'lib' / 'systemd' / 'user',
)
