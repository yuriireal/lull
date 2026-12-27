project('lull', 'cpp', 'c',
  version: '1.1.1',
  meson_version: '>= 0.62.0',
  default_options: [
    'cpp_std=c++20',
    'warning_level=2',
  ],
)

gnome = import('gnome')
i18n = import('i18n')
cpp = meson.get_compiler('cpp')

add_project_arguments(
  cpp.get_supported_arguments(['-ffunction-sections', '-fdata-sections']) + [
    '-DLULL_VERSION="@0@"'.format(meson.project_version()),
    '-DGETTEXT_PACKAGE="lull"',
    '-DLOCALEDIR="@0@"'.format(get_option('prefix') / get_option('localedir')),
  ],
  language: 'cpp',
)
add_project_link_arguments(
  cpp.get_supported_link_arguments(['-Wl,--gc-sections']),
  language: 'cpp',
)

gtk4_dep = dependency('gtk4', version: '>= 4.10')
adwaita_dep = dependency('libadwaita-1', version: '>= 1.5')
gio_dep = dependency('gio-2.0')
gio_unix_dep = dependency('gio-unix-2.0')

subdir('data')
subdir('po')

lull_core_lib = static_library('lull_core',
  files(
    'src/types.cpp',
    'src/network_monitor.cpp',
    'src/disk_monitor.cpp',
    'src/idle_state_machine.cpp',
  ),
  include_directories: include_directories('src'),
)

lull_core_dep = declare_dependency(
  link_with: lull_core_lib,
  include_directories: include_directories('src'),
)

lull_sources = files(
  'src/main.cpp',
  'src/activity_ring.cpp',
  'src/application.cpp',
  'src/main_window.cpp',
  'src/notification_manager.cpp',
  'src/preferences_dialog.cpp',
  'src/settings.cpp',
  'src/power_controller.cpp',
)

executable('lull',
  lull_sources,
  lull_resources,
  dependencies: [
    lull_core_dep,
    gtk4_dep,
    adwaita_dep,
    gio_dep,
    gio_unix_dep,
  ],
  install: true,
)

test_core = executable('test_core',
  files('tests/test_core.cpp'),
  dependencies: [lull_core_dep],
)
test('core_unit_tests', test_core)

gnome.post_install(
  glib_compile_schemas: true,
  gtk_update_icon_cache: true,
  update_desktop_database: true,
)
