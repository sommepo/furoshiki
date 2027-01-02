# Reader fork: xsystem4 as a core of Furoshiki (cores/reader_core.h at the top of the
# repository), built with `meson setup -Dlibretro=true` by tools/reader/build-core.sh:
#
#   reader_core_xsystem4   the engine (src/, as a static library), its libretro front end
#                          (libretro/libretro_xsystem4.c), the libretro host every libretro-made
#                          core shares (cores/libretro) and the glue (core_library/xsystem4_core.cpp)
#
# The engine's shaders and fonts are installed beside it, in xsystem4/.

add_languages('cpp', native : false)

furoshiki_root = '../..'
if host_machine.system() == 'windows'
    # The DLL exports reader_core_get and xsystem4_engine_get (__declspec(dllexport)) and carries every library
    # it links, so nothing of theirs is needed beside it. MSYS2's static turbojpeg carries a
    # zlib of its own with prefixed names, all but its z_errmsg table, which zlib's has too.
    platform_deps = []
    exports = []
    platform_link_args = ['-Wl,--no-undefined', '-static', '-Wl,--allow-multiple-definition']
else
    dl = meson.get_compiler('c').find_library('dl', required : false)
    if host_machine.system() == 'android'
        # OpenGL ES comes with the engine's own dependencies (glesv2); the context is the app's.
        platform_deps = [meson.get_compiler('c').find_library('log'), dl]
    else
        platform_deps = [dependency('egl'), dependency('x11'), dl]
    endif
    exports = custom_target('exports.map',
                            output : 'exports.map',
                            command : ['sh', '-c', 'echo "{ global: reader_core_get; xsystem4_engine_get; local: *; };" > @OUTPUT@'])
    platform_link_args = ['-Wl,--version-script=' + exports.full_path(), '-Wl,--no-undefined',
                          '-Wl,-Bsymbolic']
    if host_machine.system() == 'android'
        # Android 15 devices with 16 KB memory pages load only libraries aligned to them.
        platform_link_args += ['-Wl,-z,max-page-size=16384']
    endif
endif

core = shared_module('reader_core_xsystem4',
    'libretro/libretro_xsystem4.c',
    'libretro/xsystem4_front.cpp',
    'libretro/deps/libco/libco.c',
    'core_library/xsystem4_core.cpp',
    furoshiki_root / 'cores/libretro/libretro_core.cpp',
    furoshiki_root / 'shared/reader/core/crt.cpp',
    name_prefix : '',
    include_directories : [incdir, include_directories('../src', 'libretro/deps/include',
                           furoshiki_root / 'cores', furoshiki_root / 'cores/libretro',
                           furoshiki_root / 'shared')],
    c_args : ['-Wno-unused-parameter'],
    cpp_args : ['-DREADER_CORE', '-w'],
    override_options : ['cpp_std=c++20'],
    link_with : xsystem4_libretro,
    link_whole : [],
    dependencies : xsystem4_deps + platform_deps,
    link_args : platform_link_args + ['-static-libstdc++', '-static-libgcc'],
    link_depends : exports,
    install : true,
    install_dir : get_option('prefix'))
