nordstjernen_gtk_sources = files(
  'appmain.c',
  'mcp.c',
  'mcp_headless.c',
  'pagelayers.c',
  'permissions.c',
  'plugins.c',
  'pointerlock.c',
  'crashmark.c',
  'procview.c',
  'procwindow.c',
  'remotectl.c',
  'rjson.c',
  'titlerow.c',
  'uiscale.c',
  'ns_webauthn.c',
  'webdriver.c',
  '../rproc_http.c',
  '../ipc_http.c',
  '../threaddump.c',
)

if have_agent
  nordstjernen_gtk_sources += files(
    'agentactivity.c',
    'agentanswer.c',
    'agentchat.c',
    'agentclaude.c',
    'agentcodex.c',
    'agentfx.c',
    'agentlink.c',
    'agentmarks.c',
    'agentpanel.c',
    'agentproc.c',
    'agentsession.c',
    'agentsteps.c',
  )
endif

if gtk4_dep.version().version_compare('<4.22')
  nordstjernen_gtk_sources += files('icons.c')
endif

nordstjernen_gtk_deps = nordstjernen_platform_deps + [gtk4_dep, cairo, libcrypto,
                                                    libm, libpsl, libfontconfig,
                                                    ns_win_system_libs, dependency('threads')]
if gtk4_dep.version().version_compare('<4.20')
  wayland_client_dep = dependency('wayland-client', required: false)
  if wayland_client_dep.found()
    nordstjernen_gtk_deps += declare_dependency(
      compile_args: '-DNS_HAVE_WAYLAND_CLIENT=1',
      dependencies: wayland_client_dep)
  endif
endif
if host_machine.system() == 'linux'
  nordstjernen_gtk_sources += files('glprobe.c')
  nordstjernen_gtk_deps += [epoxy]
endif
if host_machine.system() == 'windows'
  nordstjernen_gtk_sources += files('webauthn_win.c')
else
  nordstjernen_gtk_deps += [cc.find_library('rt', required: false)]
endif

nordstjernen_gtk_link = [libns_platform]
if gtk4_dep.version().version_compare('<4.22')
  nordstjernen_gtk_deps += nordstjernen_deps
  nordstjernen_gtk_link = [libnordstjernen_static]
endif

nordstjernen_gtk_platform_sources = []
nordstjernen_gtk_platform_link_args = []
if host_machine.system() == 'darwin'
  add_languages('objc', native: false)
  nordstjernen_gtk_platform_sources += files('macos_dock.m')
  nordstjernen_gtk_platform_link_args += ['-framework', 'AppKit',
                                         '-framework', 'CoreGraphics',
                                         '-framework', 'OpenGL']
endif

gnome = import('gnome')
nordstjernen_icon_resources = gnome.compile_resources(
  'nordstjernen-icon-resources',
  meson.project_source_root() / 'data' / 'icons' / 'nordstjernen-icons.gresource.xml',
  source_dir: meson.project_source_root() / 'data' / 'icons',
  c_name: 'nordstjernen_icons',
)

executable(
  'nordstjernen',
  nordstjernen_gtk_sources + nordstjernen_gtk_platform_sources +
    nordstjernen_icon_resources +
    nordstjernen_win_resources + [polyfills_h, wpt_hook_h, remote_page_h,
                                  webdriver_page_h],
  link_with: nordstjernen_gtk_link,
  dependencies: nordstjernen_gtk_deps,
  include_directories: include_directories('..', '.'),
  win_subsystem: 'windows',
  link_args: nordstjernen_exe_link_args + nordstjernen_gtk_platform_link_args,
  install: true,
)
