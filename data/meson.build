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

desktop_file = i18n.merge_file(
  input: 'io.github.yuriireal.Lull.desktop.in',
  output: 'io.github.yuriireal.Lull.desktop',
  type: 'desktop',
  po_dir: '../po',
  install: true,
  install_dir: get_option('datadir') / 'applications',
)

metainfo_file = i18n.merge_file(
  input: 'io.github.yuriireal.Lull.metainfo.xml.in',
  output: 'io.github.yuriireal.Lull.metainfo.xml',
  po_dir: '../po',
  install: true,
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
