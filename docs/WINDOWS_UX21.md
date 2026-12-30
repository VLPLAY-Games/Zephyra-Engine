# Desktop UX and Windows AOT test build

This is a **TEST ONLY** development build. Release remains gated by completion of stage 5 and physical platform checks. Install the complete engine package: the desktop module ABI changed to Linux 10 / MinGW Windows 11, so modules from earlier test builds must not be mixed with these files.

## Hub 0.3.0

In **Engines & Plugins**, choose **Choose installation location...**. The library path and the selected engine path are visible; installation review shows the destination before download. Previous library locations remain discoverable. Without a custom location, Windows uses `%LOCALAPPDATA%/VLPLAY-Games/ZephyraHub/engines/<major.minor>` and Linux uses `${XDG_DATA_HOME:-$HOME/.local/share}/VLPLAY-Games/ZephyraHub/engines/<major.minor>`. Patch updates share a minor-version directory; another minor version installs separately.

Hub checks engine releases and the asset catalog on startup. Cached entries survive network failures. **Check for updates** remains available; **Update Hub** appears only for a newer version. Engine replacement also detects a changed package checksum during development, when test packages share an engine version.

For native Windows AOT, select **aot-windows-native** among the optional packages and install it for the selected engine. It is separate from prebuilt Linux/Switch exporters and from the editor download. In **Build Game**, choose **Windows (native)** and enable **Compile visual scripts to C11 (AOT kit)**. Release produces a GUI executable; Debug retains its console and debug information. Mixed, 2D and 3D are supported. The compiler is the pinned Windows x64 Zig 0.13.0 frontend and COFF linker, with matching MinGW libraries, checksums and notices. Linking uses at most four threads.

Launch Editor passes no project argument; Open Project passes exactly one project path. After a successful launch, Hub minimizes to the taskbar and keeps running. Restoring its taskbar entry reopens it. Minimized Hub throttles its event loop. Hub uses native Windows file/folder pickers; Linux uses Zenity or KDialog when available, otherwise its internal picker.

## Editor

- Engine, project launcher, Hub and auxiliary document windows use Zephyra title bars with minimize, maximize/restore and close controls. The resize corner remains available.
- Console has a persistent **Log text size** control. Log filtering, command suggestions, command names, stat options and settings searches accept mixed case; text searches use Unicode case folding.
- `stat`, `stat fps`, `stat render`, `stat memory`, `stat all` and `stat off` affect Game preview as well as Scene. `vsync on`, `vsync off`, `vsync 1` and `vsync 0` change the editor or Debug player's swap chain. Editor changes mark project settings dirty. Project VSync also applies to the auxiliary drawable. Driver-forced synchronization remains controlled by the graphics driver.
- **Type filters** opens a multi-select popup. Selected categories appear to the left of the folder tree; that panel disappears when empty. Folder navigation remains available through the tree.
- Files support Ctrl-click, Shift-click, marquee selection and Ctrl+A. Delete routes to selected assets instead of deleting the selected scene entity. Multi-file deletion reviews references and stops on a failed operation. Duplicate suggests an unused filename.
- Creation writes a unique file immediately in the current folder and focuses inline rename. Escape keeps its default name; collisions keep the editor open. Rename updates stable IDs and registered references through the content pipeline. If open documents need saving, Save All is offered before reference-changing operations. Saving commits the pending scene snapshot so the next frame does not incorrectly mark the saved scene dirty again.
- Windows engine installation offers per-account `.zproject` association. It can also be registered from **Editor Settings**. Direct `.zproject` arguments open their containing project. Windows may ask to choose the default application when another program already owns the extension.
- Offline Plugins shows the installed Switch exporter and its location. Debug portable players are supplied for native desktop and cross-desktop exports, with Mixed/2D/3D profiles; Switch remains a Release exporter.

## Validation

The combined checkpoint includes 63/63 Linux CPU/OpenGL tests, 56/56 Windows tests under Wine and 4/4 tests for each native Hub. Content Browser GUI regression covers twelve immediate creators with dirty-document preservation, multiple type filters, Ctrl+A, asset Delete routing, duplicate defaults, inline collision/cancel/rename, stable IDs and scene-reference updates on Linux and Wine. Console tests retain two Fullscreen/Restore cycles. Native document-window checks cover resize, maximize, minimize, restore and retained Actor context.

`tests/windows_native_aot.cmake` builds and runs Release/Debug × Mixed/2D/3D Windows games. It verifies PE subsystems and removes the source graph before running the compiled quit event. Windows packaging regression clicks Single data.zpak on/off and verifies persisted settings and packed/loose outputs. Package installation and CRC/hash audits use the final catalog. Physical Windows/Switch behavior and OS-specific default-app/dialog/driver policies remain manual checks.
