# Embedded block editor

The offline Scratch renderer, Russian locale, styles, pane layout, category icons,
variable/list controls and custom-procedure UI are derived from the project's own
ZMROBO extension (`extension/scratch/media`, UI version 4.4.3). The bundled
Scratch/Blockly renderer in `vendor/scratch-blocks.js` takes its block context
menu labels from the locale. Its Apache 2.0 license is in `vendor/LICENSE`.

RoboMost adds the EV3 catalog and typed blocks, C++ generator, native message
transport, C++ preview, workspace overview and navigation. All scripts, SVG media
and fonts are local files; no CDN or network resource is required by the editor.

Windows hosts the document through Microsoft WebView2. The loader's Microsoft
license is included in `native/WebView2-LICENSE.txt`; its exact SDK package and
SHA-256 hashes are recorded in `src/blocks/vendor/webview2/SOURCE.json` in the
source distribution. The separately distributed Fixed Runtime is optional when
an Evergreen WebView2 Runtime is already installed.

The ZMROBO page preserves the full project-owned 5.2.7 Scratch reference, command catalog, Python generator and migration code. It shares only the native file/actions transport, offline Scratch vendor assets, theme/pane layout and navigation with the LEGO page. Platform workspaces run in separate documents so their block definitions cannot leak across families.

LEGO controllers also use separate documents and device catalogs: EV3 generates
C++, NXT generates NXC, and SPIKE generates SPIKE 3 Python with `runloop` and
asynchronous device calls. The NXT generator defaults to standard firmware;
advanced mathematics requires the robot's explicit enhanced-firmware setting.
The SPIKE catalog and its primary-source references are in `resources/spike`.
Generic Scratch control, variable, list and custom-procedure blocks share the
same editor behavior while each controller owns the generated device API.
