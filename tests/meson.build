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
    install: false,
)

test('paths', paths_test)
test('process', process_test)
