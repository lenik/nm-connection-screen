project(
    'nm-connection-screen',
    'c',
    version: run_command(
        'sh',
        '-c', '''
        v=$(
            command -v zfr >/dev/null 2>&1 && zfr version 2>/dev/null || true
        )
        if [ -z "$v" ] && [ -f VERSION ]; then
            v=$(head -n1 VERSION | tr -d '\r')
            v=${v#v}
        fi
        if [ -z "$v" ]; then
            v="0.0.0" # FIXED TO 0.0.0, DO NOT MODIFY
        fi
        printf '%s' "$v"
        ''',
        check: false,
    ).stdout().strip(),
    license: 'AGPL-3.0-or-later',
    default_options: [
        'c_std=gnu11',
        'warning_level=2',
    ],
)

project_author = 'Lenik'
project_email = 'nm-connection-screen@bodz.net'
project_year = 2026

asciidoctor = find_program('asciidoctor', required: true)
fs = import('fs')

prefix = get_option('prefix')
bindir = prefix / get_option('bindir')
datadir = prefix / get_option('datadir')
mandir = prefix / get_option('mandir')
localedir = prefix / get_option('localedir')
pkgdocdir = datadir / 'doc' / meson.project_name()
pkgdatadir = datadir / meson.project_name()
applicationsdir = datadir / 'applications'

tabler_icons_prefix = get_option('tabler_icons_prefix')
tabler_system_outline_dir = tabler_icons_prefix / 'svg' / 'outline'
tabler_bundled_outline_dir = pkgdatadir / 'tabler-icons' / 'outline'

config_h = configuration_data()
config_h.set_quoted('PROJECT_VERSION', meson.project_version())
config_h.set_quoted('PROJECT_AUTHOR', project_author)
config_h.set_quoted('PROJECT_EMAIL', project_email)
config_h.set('PROJECT_YEAR', project_year)
config_h.set_quoted('LOCALEDIR', localedir)
config_h.set_quoted('PKGDATADIR', pkgdatadir)
config_h.set_quoted('NCS_TABLER_ICONS_PREFIX', tabler_icons_prefix)
config_h.set_quoted('NCS_TABLER_SYSTEM_OUTLINE_DIR', tabler_system_outline_dir)
config_h.set_quoted('NCS_TABLER_BUNDLED_OUTLINE_DIR', tabler_bundled_outline_dir)
config_h.set_quoted('NCS_SOURCE_TABLER_OUTLINE_DIR',
                    meson.project_source_root() / 'data' / 'tabler-icons' / 'outline')

configure_file(
    output: 'config.h',
    configuration: config_h,
)

# bas_static (default true): prefer bas-c-static so bas-c links from .a.
if get_option('bas_static')
    bas_c_dep = dependency('bas-c-static', required: true)
else
    bas_c_dep = dependency('bas-c', required: true)
endif
gtk_dep = dependency('gtk4', required: true)
nm_dep = dependency('libnm', required: true)
json_dep = dependency('json-glib-1.0', required: true)
qrencode_dep = dependency('libqrencode', required: true)
cups_dep = dependency('cups', required: true)
x11_dep = dependency('x11', required: false)
cc = meson.get_compiler('c')
m_dep = cc.find_library('m', required: false)

# LOGGER_NAME must be a C identifier (no hyphens).
bas_args = [
    '-DLOGGER_NAME=nm_connection_screen',
    '-DTEXT_DOMAIN=' + meson.project_name(),
    '-Wno-typedef-redefinition',
]

inc = include_directories('src', '.')

lib_sources = [
    'src/paths.c',
    'src/prefs.c',
    'src/groups.c',
    'src/history.c',
    'src/icons_meta.c',
    'src/conn_util.c',
    'src/bridge_util.c',
    'src/stock_icons.c',
    'src/conn_logs.c',
    'src/app_logs.c',
    'src/conn_props.c',
    'src/theme.c',
    'src/qr_util.c',
    'src/label_print.c',
    'src/nm_backend.c',
    'src/nm_backend_list.c',
    'src/nm_backend_wifi.c',
    'src/app.c',
    'src/app_window.c',
    'src/app_sidebar.c',
    'src/app_keys.c',
    'src/sidebar_fit.c',
    'src/icon_zoom.c',
    'src/window_geom.c',
    'src/ui_connections.c',
    'src/ui_conn_card.c',
    'src/ui_conn_list.c',
    'src/ui_conn_menu.c',
    'src/ui_dialogs.c',
    'src/ui_group_editor.c',
    'src/ui_group_icons.c',
    'src/ui_inspector.c',
    'src/ui_sidebar.c',
    'src/ui_style_menu.c',
    'src/ui_wifi_qr.c',
    'src/ui_scanner.c',
    'src/ui_scanner_charts.c',
]

executable(
    'nm-connection-screen',
    ['src/nm-connection-screen.c'] + lib_sources,
    include_directories: inc,
    dependencies: [bas_c_dep, gtk_dep, nm_dep, json_dep, qrencode_dep, cups_dep, x11_dep, m_dep],
    c_args: bas_args,
    install: true,
    install_dir: bindir,
)

install_symlink(
    'nmcs',
    pointing_to: 'nm-connection-screen',
    install_dir: bindir,
)

install_data(
    'data/style.css',
    install_dir: pkgdatadir,
)

install_subdir(
    'data/tabler-icons',
    install_dir: pkgdatadir,
)

install_data(
    'data/nm-connection-screen.desktop',
    install_dir: applicationsdir,
)

install_data(
    'data/udev/99-aclas-label-printer.rules',
    install_dir: prefix / 'lib' / 'udev' / 'rules.d',
)

bash_files = [
    'nm-connection-screen.bash',
]

foreach file : bash_files
    name = fs.stem(file)
    install_data(
        file,
        install_dir: datadir / 'bash-completion' / 'completions',
        rename: name,
    )
endforeach

install_data(
    [
        'LICENSE',
        'README.md',
        'README-zh_CN.md',
        'debian/changelog',
        'debian/changelog-zh_CN',
    ],
    install_dir: pkgdocdir,
)

subdir('tests')

subdir('po')

run_target(
    'look',
    command: [
        find_program('zfr'),
        'build',
        '--look',
        '-C', meson.project_source_root(),
        '-b', meson.project_build_root(),
    ],
)

run_target(
    'posync',
    command: [
        find_program('zfr'),
        'translate',
        '--sync',
        '-C', meson.project_source_root(),
    ],
)

run_target(
    'install-symlinks',
    command: [
        'bash',
        meson.project_source_root() / 'scripts' / 'install-symlinks.sh',
        meson.project_source_root(),
        meson.project_build_root(),
    ],
)

run_target(
    'uninstall-symlinks',
    command: [
        'bash',
        meson.project_source_root() / 'scripts' / 'uninstall-symlinks.sh',
        meson.project_source_root(),
        meson.project_build_root(),
    ],
)
puffs = [
    'nm-connection-screen',
]
foreach puff : puffs
  custom_target(
    puff + '-man',
    input: 'man' / (puff + '.adoc'),
    output: puff + '.1',
    command: [
      asciidoctor,
      '-b', 'manpage',
      '-a', 'project-version=' + meson.project_version(),
      '-a', 'project-year=@0@'.format(project_year),
      '-a', 'project-author=' + project_author,
      '-a', 'project-email=' + project_email,
      '-o', '@OUTPUT@',
      '@INPUT@',
    ],
    build_by_default: true,
    install: true,
    install_dir: mandir / 'man1',
  )
endforeach

# Whole-document translated man pages under man/<locale>/.
man_i18n_langs = []
foreach lang : ['ar', 'de', 'es', 'fr', 'it', 'ja', 'ko', 'zh_CN']
  if fs.is_dir(meson.project_source_root() / 'man' / lang)
    man_i18n_langs += lang
  endif
endforeach
_man_sh = find_program('sh')
foreach lang : man_i18n_langs
  foreach puff : puffs
    adoc = meson.project_source_root() / 'man' / lang / (puff + '.adoc')
    if fs.is_file(adoc)
      _loc_man = custom_target(
        puff + '-man-' + lang,
        input: adoc,
        output: puff + '-' + lang + '.1',
        command: [
          asciidoctor,
          '-b', 'manpage',
          '-a', 'project-version=' + meson.project_version(),
          '-a', 'project-year=@0@'.format(project_year),
          '-a', 'project-author=' + project_author,
          '-a', 'project-email=' + project_email,
          '-o', '@OUTPUT@',
          '@INPUT@',
        ],
        build_by_default: true,
      )
      meson.add_install_script(
        _man_sh,
        '-c',
        'base="${MESON_INSTALL_DESTDIR_PREFIX:-${DESTDIR:-}${MESON_INSTALL_PREFIX:-}}"; dest="$base/$0"; mkdir -p "$(dirname "$dest")"; install -m644 "$1" "$dest"',
        get_option('mandir') / lang / 'man1' / (puff + '.1'),
        _loc_man,
      )
    endif
  endforeach
endforeach
