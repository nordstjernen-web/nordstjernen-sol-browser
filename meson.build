project(
  'nordstjernen',
  'c',
  version: '1.0.61-dev',
  license: 'LicenseRef-NSL-1.0 OR GPL-3.0-or-later',
  default_options: [
    'c_std=gnu2x,c2x,gnu11,c11',
    'warning_level=2',
    'buildtype=release',
    'optimization=3',
    'b_ndebug=true',
    'b_pie=true',
  ],
  meson_version: '>=1.3',
)

cc = meson.get_compiler('c')

common_warning_flags = [
  '-Wshadow',
  '-Wpointer-arith',
  '-Wstrict-prototypes',
  '-Wmissing-prototypes',
  '-Wmissing-declarations',
  '-Wold-style-definition',
  '-Wcast-align',
  '-Wwrite-strings',
  '-Wformat=2',
  '-Wformat-security',
  '-Wnull-dereference',
  '-Wlogical-op',
  '-Wundef',
  '-Wvla',
  '-Winit-self',
  '-Wredundant-decls',
]

suppressed_warnings = [
  '-Wno-constant-logical-operand',
]

fortify_level = '-D_FORTIFY_SOURCE=2'
if cc.has_argument('-D_FORTIFY_SOURCE=3')
  fortify_level = '-D_FORTIFY_SOURCE=3'
endif

hardening_c_flags = [
  '-fstack-protector-strong',
  '-fstack-clash-protection',
  '-fcf-protection=full',
  '-U_FORTIFY_SOURCE',
  fortify_level,
]

hardening_link_flags = [
  '-Wl,-z,relro',
  '-Wl,-z,now',
  '-Wl,-z,noexecstack',
  '-Wl,-z,separate-code',
]

add_project_arguments(
  cc.get_supported_arguments(common_warning_flags + suppressed_warnings +
                             hardening_c_flags),
  language: 'c',
)

add_project_link_arguments(
  cc.get_supported_link_arguments(hardening_link_flags),
  language: 'c',
)

ns_buildtype = get_option('buildtype')
ns_is_release = (ns_buildtype == 'release' or ns_buildtype == 'minsize')
# Every build profile gets -O3 (default_options optimization=3), link-time
# optimisation and dead-section pruning. LTO is added here rather than through
# b_lto: fat LTO objects keep working with a plain ar and with a linker that
# has no LTO plugin, where they link as ordinary objects, while b_lto fails
# outright on such a toolchain (clang with GNU ld on Alpine). Clang has no fat
# objects outside ELF, so clang on Windows builds without LTO. -Dlto=false gives
# the faster edit-compile loop that scripts/dev.sh uses, and -Dpgo adds
# profile-guided optimisation (scripts/pgo-build.sh). Dev/non-release builds
# keep -g3 + frame pointers so step debugging still works under -O3.
ns_lto = get_option('lto') and not get_option('b_lto')
ns_lto_args = []
if ns_lto and host_machine.system() == 'darwin'
  ns_lto_args = ['-flto']
elif ns_lto and cc.get_id() == 'gcc'
  ns_lto_args = ['-flto=auto', '-ffat-lto-objects']
elif ns_lto and cc.get_id() == 'clang' and host_machine.system() != 'windows'
  ns_lto_args = ['-flto', '-ffat-lto-objects']
endif
ns_lto = ns_lto_args.length() > 0 and cc.has_multi_arguments(ns_lto_args) and cc.has_multi_link_arguments(ns_lto_args)
if ns_lto
  add_project_arguments(ns_lto_args, language: 'c')
  add_project_link_arguments(ns_lto_args, language: 'c')
endif
ns_has_lto = ns_lto or get_option('b_lto')
add_project_arguments(
  cc.get_supported_arguments(['-ffunction-sections', '-fdata-sections']),
  language: 'c',
)
add_project_link_arguments(
  cc.get_supported_link_arguments(['-Wl,--gc-sections']),
  language: 'c',
)
if ns_is_release
  add_project_link_arguments(
    cc.get_supported_link_arguments(['-Wl,-s']),
    language: 'c',
  )
else
  add_project_arguments(
    cc.get_supported_arguments(['-g3', '-fno-omit-frame-pointer']),
    language: 'c',
  )
endif
ns_pgo = get_option('pgo')
if ns_pgo != 'off'
  ns_pgo_dir = meson.project_build_root() / 'pgo'
  if cc.get_id() == 'clang' and ns_pgo == 'generate'
    ns_pgo_args = ['-fprofile-generate=' + ns_pgo_dir]
    ns_pgo_link_args = ns_pgo_args
  elif cc.get_id() == 'clang'
    ns_pgo_args = ['-fprofile-use=' + ns_pgo_dir / 'default.profdata',
                   '-Wno-profile-instr-unprofiled',
                   '-Wno-profile-instr-out-of-date',
                   '-Wno-backend-plugin']
    ns_pgo_link_args = []
  elif ns_pgo == 'generate'
    ns_pgo_args = ['-fprofile-generate', '-fprofile-update=atomic']
    ns_pgo_link_args = ns_pgo_args
  else
    ns_pgo_args = cc.get_supported_arguments(
      ['-fprofile-use', '-fprofile-correction', '-fprofile-partial-training',
       '-Wno-missing-profile', '-Wno-coverage-mismatch'])
    ns_pgo_link_args = ['-fprofile-use']
  endif
  add_project_arguments(ns_pgo_args, language: 'c')
  add_project_link_arguments(ns_pgo_link_args, language: 'c')
endif
message('nordstjernen build profile: ' +
        (ns_is_release ? 'release (stripped + hardened' : 'development (debug symbols + frame pointer + hardened') +
        (ns_has_lto ? ' + LTO' : '') +
        (ns_pgo == 'off' ? '' : ' + PGO ' + ns_pgo) + ')')

ns_profile_claude = get_option('profile') == 'claude'
ns_libcurl_min = ns_profile_claude ? '>=8.5' : '>=8.11'
ns_sqlite_min = ns_profile_claude ? '>=3.45' : '>=3.46.1'
if ns_profile_claude
  message('profile=claude: libcurl ' + ns_libcurl_min + ' and sqlite3 ' +
          ns_sqlite_min + ' accepted, WebSocket optional at runtime; ' +
          'not for packaged builds')
endif

is_android = host_machine.system() == 'android'
# is_mobile drops GTK 4, gdk-pixbuf, epoxy/WebGL and the desktop-only helper
# executables, building only libnordstjernen.
is_mobile = is_android
if is_mobile
  add_project_arguments('-DNS_MOBILE=1', language: 'c')
endif

if get_option('app_store')
  if host_machine.system() != 'darwin'
    error('-Dapp_store=true builds for the Mac App Store and needs macOS')
  endif
  add_project_arguments('-DNS_APP_STORE=1', language: 'c')
endif

# Android builds only the embeddable engine library, driven by the JNI host app
# in android/. It links the GLib/cairo/pango graphics stack directly instead of
# GTK 4: the engine uses no GTK widgets, and GdkTexture is replaced by the
# ns_texture abstraction (src/texture.c). gtk4 is therefore desktop-only.
# The engine paints with Cairo/Pango and wraps decoded images in the
# ns_texture abstraction (no GdkTexture), so the graphics stack is declared
# directly rather than pulled in transitively through gtk4. The toolkit
# (gtk4/epoxy) stays out of the shared engine deps and is added only to the
# GTK shell, keeping the out-of-process renderer and the embeddable library
# free of GTK. The GTK shell itself is a feature: disabling it yields a
# renderer-only build that needs no GTK 4 at all.
gtk_feature = get_option('gtk')
gtk4_min = host_machine.system() == 'windows' ? '>=4.22.1' : '>=4.14'
use_web_text_lib = not is_mobile and get_option('web-text-lib').allowed()

# web-text-lib enforces the text-stack floors from inside its own build, where a
# too-old library surfaces as a bare version mismatch and only the first of
# several is reported. Checking every hard floor here first names them all.
ns_dependency_floors = [['libcurl', ns_libcurl_min],
                        ['sqlite3', ns_sqlite_min]]
if use_web_text_lib
  ns_dependency_floors += [
    ['glib-2.0', '>=2.80'],
    ['gobject-2.0', '>=2.80'],
    ['gio-2.0', '>=2.80'],
    ['cairo', '>=1.18'],
    ['harfbuzz', '>=8.3'],
    ['fribidi', '>=1.0.6'],
    ['fontconfig', '>=2.15'],
  ]
endif
if not is_mobile and gtk_feature.enabled()
  ns_dependency_floors += [['gtk4', gtk4_min]]
endif
ns_unmet_floors = []
ns_libcurl_floor_unmet = false
foreach floor : ns_dependency_floors
  if not dependency(floor[0], version: floor[1], required: false).found()
    installed = dependency(floor[0], required: false)
    ns_unmet_floors += '  @0@ @1@ (@2@)'.format(floor[0], floor[1],
      installed.found() ? 'found ' + installed.version() : 'not found')
    if floor[0] == 'libcurl'
      ns_libcurl_floor_unmet = true
    endif
  endif
endforeach
if ns_unmet_floors.length() > 0
  ns_floor_hint = ''
  if use_web_text_lib
    ns_floor_hint = (' -Dweb-text-lib=disabled drops the text-stack floors by ' +
                     'shaping through the system Pango.')
  endif
  if ns_libcurl_floor_unmet and not ns_profile_claude
    ns_floor_hint += (' -Dprofile=claude accepts libcurl 8.5, without ' +
                      'WebSocket, and sqlite3 3.45, for development builds ' +
                      'only.')
  endif
  error('Nordstjernen needs newer system libraries than this machine has:\n' +
        '\n'.join(ns_unmet_floors) + '\n' +
        'Ubuntu 25.04, Debian 13 and Fedora 42 are the oldest releases of ' +
        'their distributions that ship all of them.' + ns_floor_hint)
endif

glib       = dependency('glib-2.0')
gobject    = dependency('gobject-2.0')
gio        = dependency('gio-2.0')
cairo      = dependency('cairo')

# Text is shaped through web-text-lib (src/web-text-lib/), the in-tree Pango
# fork that caches finished glyph strings across layouts; every symbol in it is
# renamed, because GTK loads the system Pango into the same process. Android
# links the system Pango instead -- the fork requires fontconfig -- and
# src/ns_pango_names.h maps the renamed API back for it. Its targets are
# declared after the last project argument.
if use_web_text_lib
  add_project_arguments('-DNS_USE_WEB_TEXT_LIB=1', language: 'c')
else
  pango      = dependency('pango')
  pangocairo = dependency('pangocairo')
endif

if not is_mobile
  # libepoxy is the GL/EGL dispatch layer for WebGL. It lives in the shared
  # engine deps (not the GTK shell) because WebGL renders to an offscreen
  # EGL/GLES context in the renderer, with no toolkit involved.
  epoxy      = dependency('epoxy')
  have_egl   = cc.has_header('epoxy/egl.h', dependencies: epoxy)
  if host_machine.system() == 'linux' and not have_egl
    error('WebGL needs libepoxy built with EGL support (epoxy/egl.h)')
  endif
endif

# Every WebGL shader is validated by the Khronos glslang front end before it
# reaches the GPU driver (src/glsl_validate.c), so WebGL is built only when
# glslang is present. Its pkg-config file names libraries that no longer
# exist (MachineIndependent, GenericCodeGen), so it is consulted only for the
# library and include directories -- which Homebrew and the BSD package
# prefixes keep off the default search paths -- and the two real libraries are looked up directly.
have_glslang = false
glslang_deps = []
if not is_mobile
  glslang_feature = get_option('glslang')
  if glslang_feature.allowed()
    glslang_pc = dependency('glslang', method: 'pkg-config', required: false)
    glslang_lib_dirs = []
    glslang_cflags = []
    if glslang_pc.found()
      glslang_libdir = glslang_pc.get_variable(pkgconfig: 'libdir', default_value: '')
      glslang_incdir = glslang_pc.get_variable(pkgconfig: 'includedir', default_value: '')
      if glslang_libdir != ''
        glslang_lib_dirs = [glslang_libdir]
      endif
      if glslang_incdir != ''
        glslang_cflags = ['-I' + glslang_incdir]
      endif
    else
      glslang_prefixes = {
        'darwin': ['/opt/homebrew', '/usr/local'],
        'freebsd': ['/usr/local'],
        'dragonfly': ['/usr/local'],
        'openbsd': ['/usr/local'],
        'netbsd': ['/usr/pkg'],
      }.get(host_machine.system(), [])
      foreach glslang_prefix : glslang_prefixes
        glslang_lib_dirs += glslang_prefix / 'lib'
        glslang_cflags += '-I' + glslang_prefix / 'include'
      endforeach
    endif
    glslang_lib = cc.find_library('glslang', dirs: glslang_lib_dirs,
                                  required: false)
    glslang_limits = cc.find_library('glslang-default-resource-limits',
                                     dirs: glslang_lib_dirs, required: false)
    have_glslang = glslang_lib.found() and glslang_limits.found() and \
                   cc.has_header('glslang/Include/glslang_c_interface.h',
                                 args: glslang_cflags) and \
                   cc.has_header('glslang/Public/resource_limits_c.h',
                                 args: glslang_cflags)
    if have_glslang
      glslang_deps = [declare_dependency(compile_args: glslang_cflags),
                      glslang_lib, glslang_limits, dependency('threads')]
      cxx_runtime_name = host_machine.system() == 'darwin' ? 'c++' : 'stdc++'
      cxx_runtime = cc.find_library(cxx_runtime_name, required: false)
      if cxx_runtime.found()
        glslang_deps += cxx_runtime
      endif
    else
      error('WebGL needs the glslang shader validator: install glslang-dev (Debian/Ubuntu), glslang-devel (Fedora/openSUSE) or glslang (Arch, Alpine, FreeBSD, MSYS2, Homebrew), or pass -Dglslang=disabled to build without WebGL')
    endif
  else
    warning('-Dglslang=disabled: WebGL is not built, because shaders would reach the GPU driver unvalidated')
  endif
endif

have_gtk = false
if not is_mobile and gtk_feature.allowed()
  gtk4 = dependency('gtk4', version: gtk4_min, required: gtk_feature)
  if gtk4.found()
    have_gtk = true
    gtk4_dep = gtk4
    if host_machine.system() == 'windows'
      message('GTK @0@ — Windows requires the MSYS2 stock GTK (>= 4.22.1).'.format(gtk4.version()))
    elif gtk4.version().version_compare('>=4.22')
      message('GTK @0@ — preferred (>= 4.22).'.format(gtk4.version()))
    else
      warning('GTK @0@ meets the 4.14 minimum, but Nordstjernen prefers >= 4.22 for the newer GSK renderers.'.format(gtk4.version()))
    endif
  endif
endif
gmodule = dependency('gmodule-2.0')
libcurl = dependency('libcurl', version: ns_libcurl_min)
if cc.has_header_symbol('curl/curl.h', 'CURLOPT_PRIORITY_URGENCY', dependencies: libcurl)
  add_project_arguments('-DNS_CURL_HAVE_PRIORITY=1', language: 'c')
  message('libcurl: RFC 9218 request priorities')
endif
libcurl_protocols = libcurl.get_variable(pkgconfig: 'supported_protocols', default_value: '')
if libcurl_protocols != '' and not libcurl_protocols.split().contains('WS')
  if ns_profile_claude
    warning('libcurl @0@ is built without the ws/wss protocols: the WebSocket constructor throws in this build.'.format(libcurl.version()))
  else
    error('libcurl @0@ is built without the ws/wss protocols; WebSocket needs a libcurl with WebSocket support. -Dprofile=claude builds without it for development only.'.format(libcurl.version()))
  endif
endif
libcrypto = dependency('libcrypto')
libm = cc.find_library('m', required: false)

libuchardet = dependency('uchardet')

libpsl = dependency('libpsl')

sqlite3 = dependency('sqlite3', version: ns_sqlite_min)
sqlite3_wal_reset_fixed = sqlite3.version().version_compare('>=3.51.3') or \
  (sqlite3.version().version_compare('>=3.50.7') and
   sqlite3.version().version_compare('<3.51'))
if not sqlite3_wal_reset_fixed
  warning(('sqlite3 @0@ predates the upstream fix for the WAL-reset database ' +
           'corruption bug (3.51.3, 3.50.7); use a newer SQLite unless your ' +
           'distribution has backported it.').format(sqlite3.version()))
endif

if not is_mobile and have_glslang
  add_project_arguments('-DNS_ENABLE_WEBGL=1', language: 'c')
  # The offscreen GL context (src/glctx.c) has three backends: WGL on Windows,
  # CGL on macOS (which has no EGL — its epoxy dispatches to the OpenGL
  # framework, and its GL 4.1 core profile compiles GLSL-ES shaders), and EGL
  # everywhere else. Pick CGL on darwin, otherwise EGL when its header is
  # present; without any, ns_gl_context_create() stubs out and WebGL is simply
  # unavailable rather than failing the build.
  if host_machine.system() == 'darwin'
    add_project_arguments('-DNS_HAVE_CGL=1', language: 'c')
  elif have_egl
    add_project_arguments('-DNS_HAVE_EGL=1', language: 'c')
  endif
endif

# WebGPU (navigator.gpu) layers src/webgpu.c over the external wgpu-native
# library; the webgpu.h/wgpu.h headers are vendored in-tree (pinned API). The
# library comes from pkg-config (wgpu_native), an extracted release passed with
# -Dwgpu_native_root, or -- on the desktop platforms wgpu-native publishes
# glibc/macOS/MinGW releases for -- the pinned release fetched by the
# subprojects/wgpu-native-<platform>.wrap and linked statically. On those
# platforms WebGPU, like WebGL, is a required part of the build; elsewhere
# (the BSDs, musl, Android) it stays optional. -Dwebgpu=disabled always
# drops it. At runtime it is on by default, like WebGL; Settings can turn it
# off, and --enable-webgpu (NS_WEBGPU_ALLOW=1) overrides that.
have_webgpu = false
webgpu_dep = declare_dependency()
webgpu_feature = get_option('webgpu')
wgpu_platform = ''
if host_machine.cpu_family() in ['x86_64', 'aarch64']
  if host_machine.system() == 'linux' and cc.get_define('__GLIBC__',
      prefix: '#include <features.h>') != ''
    wgpu_platform = 'linux-' + host_machine.cpu_family()
  elif host_machine.system() == 'darwin'
    wgpu_platform = 'macos-' + host_machine.cpu_family()
  elif host_machine.system() == 'windows' and host_machine.cpu_family() == 'x86_64'
    wgpu_platform = 'windows-x86_64-gnu'
  endif
endif
webgpu_required = wgpu_platform != '' or webgpu_feature.enabled()
if not webgpu_feature.disabled() and not is_mobile
  wgpu_lib = dependency('wgpu_native', required: false)
  wgpu_root = get_option('wgpu_native_root')
  if not wgpu_lib.found() and wgpu_root != ''
    wgpu_lib = cc.find_library('wgpu_native', dirs: [wgpu_root / 'lib'],
                               required: false)
  endif
  if not wgpu_lib.found() and wgpu_platform != ''
    wgpu_lib = subproject('wgpu-native-' + wgpu_platform).get_variable('wgpu_native_dep')
  endif
  if wgpu_lib.found()
    webgpu_dep = declare_dependency(
      include_directories: include_directories('third_party/wgpu-native/include'),
      dependencies: [
        wgpu_lib,
        cc.find_library('dl', required: false),
        cc.find_library('m', required: false),
        dependency('threads'),
      ],
    )
    add_project_arguments('-DND_HAVE_WEBGPU=1', language: 'c')
    have_webgpu = true
    message('WebGPU: built over wgpu-native -- on by default, switchable in Settings')
  elif webgpu_required
    error('WebGPU needs wgpu-native: install its pkg-config file (wgpu_native), ' +
          'pass -Dwgpu_native_root=/path/to/extracted/release, or ' +
          '-Dwebgpu=disabled to build without it')
  else
    message('WebGPU: not built (wgpu-native has no release for this platform; ' +
            'pass -Dwgpu_native_root or install its pkg-config to enable)')
  endif
endif

# WebRTC layers src/webrtc.c over the external libdatachannel library (ICE,
# DTLS, SRTP and SCTP data channels). It is a system package or a prefix
# named with -Ddatachannel_root, never vendored and never fetched.
have_webrtc = false
webrtc_dep = declare_dependency()
webrtc_feature = get_option('webrtc')
if not webrtc_feature.disabled() and not is_mobile
  datachannel_lib = dependency('libdatachannel', required: false)
  if not datachannel_lib.found()
    datachannel_lib = dependency('LibDataChannel', method: 'cmake',
                                 modules: ['LibDataChannel::LibDataChannel'],
                                 required: false)
  endif
  datachannel_root = get_option('datachannel_root')
  if not datachannel_lib.found() and datachannel_root != ''
    datachannel_bin = cc.find_library('datachannel',
                                      dirs: [datachannel_root / 'lib'],
                                      required: false)
    if datachannel_bin.found()
      datachannel_lib = declare_dependency(
        dependencies: datachannel_bin,
        include_directories: include_directories(datachannel_root / 'include'),
      )
    endif
  endif
  opus_lib = dependency('opus', required: false)
  if datachannel_lib.found() and opus_lib.found() and cc.has_function(
       'rtcSetMediaInterceptorCallback', prefix: '#include <rtc/rtc.h>',
       dependencies: datachannel_lib)
    vpx_lib = dependency('vpx', required: false)
    if vpx_lib.found()
      add_project_arguments('-DNS_HAVE_VPX=1', language: 'c')
    else
      message('WebRTC: no libvpx, calls carry audio only')
    endif
    webrtc_dep = declare_dependency(
      dependencies: [datachannel_lib, opus_lib, vpx_lib])
    add_project_arguments('-DNS_HAVE_WEBRTC=1', language: 'c')
    have_webrtc = true
  elif webrtc_feature.enabled()
    error('WebRTC needs libdatachannel 0.22 or newer and libopus: install ' +
          'them, pass -Ddatachannel_root=/its/prefix, or -Dwebrtc=disabled')
  else
    message('WebRTC: not built (libdatachannel or libopus not found; ' +
            'pass -Ddatachannel_root to enable)')
  endif
endif

have_agent = not get_option('agent').disabled()
if have_agent
  add_project_arguments('-DNS_HAVE_AGENT=1', language: 'c')
endif
pdfjs_sub = subproject('pdfjs-dist', required: get_option('pdfjs'))
have_pdfjs = pdfjs_sub.found()
if have_pdfjs
  add_project_arguments('-DNS_HAVE_PDFJS=1', language: 'c')
endif

libfontconfig = dependency('fontconfig', required: false)
have_fontconfig = libfontconfig.found()
if have_fontconfig
  add_project_arguments('-DNS_HAVE_FONTCONFIG=1', language: 'c')
endif
if use_web_text_lib
  have_pangoft2 = true
else
  libpangoft2 = dependency('pangoft2', required: false)
  have_pangoft2 = libpangoft2.found()
endif
if have_pangoft2
  add_project_arguments('-DNS_HAVE_PANGOFT2=1', language: 'c')
endif

libfreetype = dependency('freetype2', required: false)
have_freetype = libfreetype.found()
if have_freetype
  add_project_arguments('-DNS_HAVE_FREETYPE=1', language: 'c')
endif

# Brotli: the br Content-Encoding, and WOFF2 web fonts. FreeType 2.10.2 and
# later decode WOFF2 themselves when built with Brotli, which the installed
# ftoption.h records; only a FreeType without it (Homebrew's) needs
# src/woff2.c to decode them over libbrotlidec.
libbrotlidec = dependency('libbrotlidec', required: false)
if libbrotlidec.found()
  add_project_arguments('-DNS_HAVE_BROTLI_DEC=1', language: 'c')
endif
freetype_reads_woff2 = have_freetype and cc.compiles('''
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_CONFIG_OPTIONS_H
#if !defined(FT_CONFIG_OPTION_USE_BROTLI) || FREETYPE_MAJOR * 10000 + FREETYPE_MINOR * 100 + FREETYPE_PATCH < 21002
#error FreeType does not decode WOFF2
#endif
''', dependencies: libfreetype, name: 'FreeType decodes WOFF2')
have_woff2 = libbrotlidec.found() and not freetype_reads_woff2
if have_woff2
  add_project_arguments('-DNS_HAVE_WOFF2=1', language: 'c')
endif

# zstd Content-Encoding; without it the browser stops advertising zstd.
libzstd = dependency('libzstd', required: false)
if libzstd.found()
  add_project_arguments('-DNS_HAVE_ZSTD=1', language: 'c')
endif

libwebp = dependency('libwebp')
libwebpdemux = dependency('libwebpdemux')

avif_feature = get_option('avif').disable_auto_if(is_mobile)
libavif = dependency('libavif', required: avif_feature)
have_avif = libavif.found() and not is_mobile
if have_avif
  add_project_arguments('-DNS_HAVE_AVIF=1', language: 'c')
endif

jxl_feature = get_option('jxl').disable_auto_if(is_mobile)
libjxl = dependency('libjxl', required: jxl_feature)
have_jxl = libjxl.found() and not is_mobile
if have_jxl
  add_project_arguments('-DNS_HAVE_JXL=1', language: 'c')
endif

# Inline WebM (VP9/VP8 + Opus/Vorbis) over FFmpeg's libav* (github.com/FFmpeg/
# FFmpeg, not the defunct Libav fork). Required on Linux and Windows, where WebM
# is the dominant format served by YouTube and other sites and would otherwise
# not play inline; auto-detected on macOS; excluded on Android, whose
# dependency sysroot (android/scripts/build-deps.sh) does not cross-build
# FFmpeg, so WebM there only reports its URL to the embedder.
#
# The version floors are the library sonames of FFmpeg 6.0 (2023) — the oldest
# release carrying the new AVChannelLayout API this code uses — so a stock Linux
# build links the system FFmpeg (Ubuntu 24.04 ships 6.1, and every later FFmpeg
# through 8.0 also satisfies these floors) with no source build. The
# macOS/Windows packages bundle a minimal LGPL FFmpeg built by
# scripts/build-ffmpeg-lgpl.sh. Below 6.0 the required build fails on
# Linux/Windows and WebM disables on macOS.
libav_required = get_option('libav').enable_auto_if(
  host_machine.system() in ['windows', 'linux'])
libavformat = dependency('libavformat', version: '>=60', required: libav_required)
libavcodec = dependency('libavcodec', version: '>=60', required: libav_required)
libavutil = dependency('libavutil', version: '>=58', required: libav_required)
libswscale = dependency('libswscale', version: '>=7', required: libav_required)
libswresample = dependency('libswresample', version: '>=4', required: libav_required)
have_libav = libavformat.found() and libavcodec.found() and libavutil.found() \
  and libswscale.found() and libswresample.found() and not is_mobile
if have_libav
  add_project_arguments('-DNS_HAVE_LIBAV=1', language: 'c')
endif

# H.264 video and AAC audio decode through the operating system's own codecs,
# so the binary carries no patent-encumbered decoder and pays no codec licence:
# Media Foundation on Windows, VideoToolbox/AudioToolbox on macOS,
# MediaCodec on Android, and GStreamer elsewhere (which in turn picks VA-API,
# V4L2 or a software decoder installed on the system). libav still demuxes the
# MP4 container; see src/media_os.h and docs/media.md.
media_os_backend = 'none'
media_os_deps = []
if host_machine.system() == 'windows'
  media_os_backend = 'mf'
  media_os_deps += [cc.find_library('mfuuid'),
                    cc.find_library('ole32')]
elif host_machine.system() == 'darwin'
  media_os_backend = 'vt'
  media_os_deps += [dependency('appleframeworks',
                               modules: ['VideoToolbox', 'AudioToolbox',
                                         'CoreMedia', 'CoreVideo',
                                         'CoreFoundation'])]
elif is_android
  media_os_backend = 'android'
  media_os_deps += [cc.find_library('mediandk')]
else
  gst_required = get_option('gstreamer').enable_auto_if(
    host_machine.system() == 'linux')
  gst_core = dependency('gstreamer-1.0', version: '>=1.20',
                        required: gst_required)
  gst_app = dependency('gstreamer-app-1.0', version: '>=1.20',
                       required: gst_required)
  gst_video = dependency('gstreamer-video-1.0', version: '>=1.20',
                         required: gst_required)
  if gst_core.found() and gst_app.found() and gst_video.found()
    media_os_backend = 'gst'
    media_os_deps += [gst_core, gst_app, gst_video]
    add_project_arguments('-DNS_MEDIA_OS_GST=1', language: 'c')
  endif
endif
if media_os_backend == 'none'
  add_project_arguments('-DNS_MEDIA_OS_NONE=1', language: 'c')
endif
add_languages('rust', native: false)
if meson.get_compiler('rust').version().version_compare('<1.100')
  error('Nordstjernen needs rustc 1.100 or newer for its HTML and URL parsers (found @0@).'.format(
        meson.get_compiler('rust').version()))
endif
media_os_sources = files('src/media_os.c')
if media_os_backend != 'none'
  media_os_sources += files('src/media_os_' + media_os_backend + '.c')
endif
# Without libav there is no MP4 demuxer, so the in-tree one (src/mp4.c) feeds
# the OS decoder instead: Android and macOS builds without FFmpeg.
have_os_mp4 = media_os_backend != 'none' and not have_libav
if have_os_mp4
  add_project_arguments('-DNS_HAVE_OS_MP4=1', language: 'c')
endif

libenchant = dependency('enchant-2', required: get_option('enchant'))
have_enchant = libenchant.found() and not is_mobile
if have_enchant
  add_project_arguments('-DNS_HAVE_ENCHANT=1', language: 'c')
endif

libseccomp = dependency(
  'libseccomp',
  required: host_machine.system() == 'linux',
)
have_seccomp = libseccomp.found() and not is_mobile
if have_seccomp
  add_project_arguments('-DNS_HAVE_SECCOMP=1', language: 'c')
endif

have_usdt = false
if host_machine.system() == 'linux' and not is_mobile and not get_option('usdt').disabled()
  have_usdt = cc.has_header('sys/sdt.h')
endif
if get_option('usdt').enabled() and not have_usdt
  error('-Dusdt=enabled needs sys/sdt.h on Linux (Debian/Ubuntu systemtap-sdt-dev, Fedora systemtap-sdt-devel)')
endif
if have_usdt
  add_project_arguments('-DNS_HAVE_USDT=1', language: 'c')
endif

have_tracelogging = host_machine.system() == 'windows'
if have_tracelogging
  add_project_arguments('-DNS_HAVE_TRACELOGGING=1', language: 'c')
endif

libwuffs = dependency('wuffs', fallback: ['wuffs', 'wuffs_dep'])
libplmpeg = dependency('plmpeg', fallback: ['plmpeg', 'plmpeg_dep'])
zlib = dependency('zlib')

fs = import('fs')
build_date = get_option('build_date')
if build_date == ''
  date_cmd = run_command('date', '-u', '+%Y-%m-%d', check: false)
  if date_cmd.returncode() == 0
    build_date = date_cmd.stdout().strip()
  endif
endif
add_project_arguments('-DNS_BUILD_DATE="' + build_date + '"', language: 'c')
add_project_arguments('-DNS_VERSION="' + meson.project_version() + '"', language: 'c')

if use_web_text_lib
  subdir('src/web-text-lib')
  pango       = web_text_dep
  pangocairo  = web_text_cairo_dep
  libpangoft2 = web_text_fc_dep
endif

subdir('src/quickjs-bellard')
message('JS engine: quickjs (in-tree fork of Bellard\'s QuickJS ' +
        bqjs_version + ', full DOM bindings)')

wasm_unsupported_cpu = host_machine.cpu_family() == 'x86'
if get_option('wasm').enabled() and wasm_unsupported_cpu
  error('wasm (WAMR) is not supported on 32-bit x86; build with -Dwasm=disabled')
endif
wasm_feature = get_option('wasm').disable_auto_if(wasm_unsupported_cpu)
have_wasm = false
have_wasm_simd = false
simde_dep = declare_dependency()
if wasm_feature.allowed()
  wasm_simd_feature = get_option('wasm_simd')
  if wasm_simd_feature.allowed()
    simde_dep = dependency('simde', required: false)
    if not simde_dep.found() and cc.has_header('simde/wasm/simd128.h')
      simde_dep = declare_dependency()
    endif
    if not simde_dep.found()
      simde_dep = dependency('simde', required: wasm_simd_feature,
                             fallback: ['simde', 'simde_dep'])
    endif
    have_wasm_simd = simde_dep.found()
  endif
  libwamr = subproject('wamr', default_options: {'simd': have_wasm_simd}).get_variable('libwamr')
  have_wasm = true
else
  libwamr = declare_dependency()
endif

install_subdir(
  'data/icons/hicolor',
  install_dir: get_option('datadir') / 'icons',
  exclude_files: ['scalable/apps/nordstjernen.gif'],
)

install_data(
  'data/icons/hicolor/scalable/apps/nordstjernen.gif',
  install_dir: get_option('datadir') / 'nordstjernen',
)

if host_machine.system() not in ['windows', 'android']
  install_man(
    'data/nordstjernen.1',
    'data/nordstjernen-renderer.1',
    'data/nordstjernen-audio.1',
  )
endif

install_data(
  'License.md',
  'COPYING',
  'THIRD-PARTY-LICENSES.md',
  install_dir: get_option('datadir') / 'nordstjernen',
)

install_data(
  'data/safebrowsing.list',
  install_dir: get_option('datadir') / 'nordstjernen',
)

install_subdir(
  'data/i18n',
  install_dir: get_option('datadir') / 'nordstjernen',
)

install_data(
  'data/nordstjernen.desktop',
  install_dir: get_option('datadir') / 'applications',
  rename: 'org.nordstjernen.WebBrowser.desktop',
)

install_data(
  'data/org.nordstjernen.WebBrowser.metainfo.xml',
  install_dir: get_option('datadir') / 'metainfo',
)

summary({
  'WebAssembly (WAMR)': have_wasm,
  'WebAssembly SIMD (SIMDe)': have_wasm_simd,
  'WebGL (glslang shader validator)': have_glslang,
  'WebGPU (wgpu-native)': have_webgpu,
  'WebRTC (libdatachannel)': have_webrtc,
  'WebM video (FFmpeg libav*)': have_libav,
  'H.264/AAC OS decoders': media_os_backend,
  'AVIF images (libavif)': have_avif,
  'JPEG XL images (libjxl)': have_jxl,
  'USDT trace probes (sys/sdt.h)': have_usdt,
  'TraceLogging trace events (ETW)': have_tracelogging,
  'PDF viewer (PDF.js)': have_pdfjs,
  'Agent panel': have_agent,
  'Spell-checking (Enchant)': have_enchant,
}, section: 'Features', bool_yn: true)
summary({'GTK 4 shell': have_gtk}, section: 'Shells', bool_yn: true)

ns_parsers_rust_args = ['--edition=2024', '-C', 'panic=abort']
ns_url_rs = static_library('ns_url', 'src/url_rs/lib.rs',
  rust_abi: 'rust',
  rust_args: ns_parsers_rust_args,
)
ns_html5_rs = static_library('ns_html5', 'src/html5_rs/lib.rs',
  rust_abi: 'rust',
  rust_args: ns_parsers_rust_args,
)
ns_parsers_rs_raw = static_library('ns_parsers_rs_raw', 'src/parsers_rs/lib.rs',
  rust_abi: 'c',
  rust_args: ns_parsers_rust_args,
  link_with: [ns_url_rs, ns_html5_rs],
)

ns_rust_isolate_std = have_webgpu
ns_rust_system_libs = []
ns_rust_system_lib_names = []
if host_machine.system() == 'windows'
  ns_rust_system_lib_names = ['kernel32', 'advapi32', 'ntdll', 'userenv',
                              'ws2_32', 'dbghelp', 'bcrypt', 'synchronization']
elif host_machine.system() == 'darwin'
  ns_rust_system_lib_names = ['iconv']
endif
foreach name : ns_rust_system_lib_names
  ns_rust_system_libs += cc.find_library(name, required: false)
endforeach
if ns_rust_isolate_std
  ns_rust_localize = find_program('scripts/rust-staticlib-localize.sh')
  ns_rust_ld = find_program('ld')
  ns_rust_ar = find_program('ar')
  ns_rust_objcopy = host_machine.system() == 'darwin' ? ns_rust_ar : find_program('objcopy')
  ns_rust_localize_command = [ns_rust_localize, '@INPUT@', '@OUTPUT@',
                              host_machine.system(), host_machine.cpu_family(),
                              ns_rust_ld, ns_rust_objcopy, ns_rust_ar]
  ns_parsers_rs_lib = custom_target('ns_parsers_rs',
    input: ns_parsers_rs_raw,
    output: 'libns_parsers_rs.a',
    command: ns_rust_localize_command + ['ns_rs_*'],
  )
  ns_parsers_rs_dep = declare_dependency(link_with: ns_parsers_rs_lib,
                                         dependencies: ns_rust_system_libs)
else
  ns_parsers_rs_dep = declare_dependency(link_with: ns_parsers_rs_raw,
                                         dependencies: ns_rust_system_libs)
endif

subdir('src')
