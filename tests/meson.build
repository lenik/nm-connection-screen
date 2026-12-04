test_inc = include_directories('../src', '..')

commons_test = executable(
    'commons_test',
    [
        'commons_test.c',
        '../src/commons.c',
    ],
    include_directories: test_inc,
    dependencies: [dependency('glib-2.0')],
    install: false,
)
test('commons', commons_test)

history_test = executable(
    'history_test',
    [
        'history_test.c',
        '../src/commons.c',
        '../src/history.c',
    ],
    include_directories: test_inc,
    dependencies: [dependency('glib-2.0'), dependency('json-glib-1.0')],
    install: false,
)
test('history', history_test)

groups_test = executable(
    'groups_test',
    [
        'groups_test.c',
        '../src/commons.c',
        '../src/groups.c',
    ],
    include_directories: test_inc,
    dependencies: [dependency('glib-2.0'), dependency('json-glib-1.0')],
    install: false,
)
test('groups', groups_test)
