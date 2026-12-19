paths_test = executable(
    'paths_test',
    [
        'paths_test.c',
        '../src/paths.c',
    ],
    include_directories: include_directories('../src'),
    install: false,
)

process_test = executable(
    'process_test',
    [
        'process_test.cpp',
        '../src/gui/process.cpp',
    ],
    include_directories: include_directories('../src'),
    dependencies: [fdmux_dep],
    install: false,
)

test('paths', paths_test)
test('process', process_test)

if nemo_dep.found()
    dl_dep = meson.get_compiler('c').find_library('dl', required: false)
    nemo_plugin_test = executable(
        'nemo_plugin_test',
        'nemo_plugin_test.c',
        dependencies: [nemo_dep, dl_dep],
        install: false,
    )
    test('nemo_plugin', nemo_plugin_test, args: [nemo_mod.full_path()], depends: [nemo_mod])
endif

test(
    'gui_e2e',
    find_program('bash'),
    args: [
        meson.current_source_dir() / 'gui_e2e_test.sh',
        meson.project_build_root(),
        meson.project_source_root(),
    ],
    depends: [dwarfs_viewer_exe, dwarfs_archiver_exe, dwarfs_fm_exe],
    timeout: 120,
)
