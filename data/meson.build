lull_resources = gnome.compile_resources(
  'lull-resources',
  'lull.gresource.xml',
  source_dir: '.',
)

install_data(
  'io.github.yuriireal.Lull.gschema.xml',
  install_dir: get_option('datadir') / 'glib-2.0' / 'schemas',
)

gnome.compile_schemas(
  build_by_default: true,
  depend_files: files('io.github.yuriireal.Lull.gschema.xml'),
)

install_data(
  'io.github.yuriireal.Lull.desktop',
  install_dir: get_option('datadir') / 'applications',
)

install_data(
  'io.github.yuriireal.Lull.metainfo.xml',
  install_dir: get_option('datadir') / 'metainfo',
)

install_data(
  'icons/hicolor/scalable/apps/io.github.yuriireal.Lull.svg',
  install_dir: get_option('datadir') / 'icons' / 'hicolor' / 'scalable' / 'apps',
)

install_data(
  'icons/hicolor/symbolic/apps/io.github.yuriireal.Lull-symbolic.svg',
  install_dir: get_option('datadir') / 'icons' / 'hicolor' / 'symbolic' / 'apps',
)
