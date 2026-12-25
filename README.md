# FileBlast

The browser uses KitFS action groups for clipboard operations, selection,
favourites, Open With, archive creation/extraction, and Run/Install. Run/Install
appears only for supported files: APKs on Android, executable files on Unix-like
desktops, and executable/installer formats on Windows. Android uses the system
installer and its normal source-permission flow. Remote APKs are materialized
locally for installation. ZIP creation streams data, supports cancellation, and
chooses a numbered output name instead of overwriting an archive.

The updated Kit2D font module provides smooth cached browser text when available.
Holding the D-pad or Up/Down key continuously moves selection; release stops it.

A cross-device **Files app for desktop, phones and TVs**. KitFS provides file
access and browsing. Kit2D owns the window, rendering, input and clipboard.

FileBlast automatically uses **KitFS TV layout** on TVs (Android TV, Apple TV, landscape displays) and **KitFS Phone layout** on phones (Android, iOS, portrait/touch displays)—giving you one unified file manager for **Local storage**, **SMB/SMBS**, **WebDAV/WebDAVS**, and **FTP/FTPS**.

## Features

- **Adaptive TV & Phone Experience**:
  - **TV Layout (`kitfs::ui::LayoutMode::Tv`)**: 10-foot landscape UI (`1280×720`) with D-Pad / TV remote / gamepad navigation and a persistent right-hand **Actions Rail** (`Open With`, `Extract`, `Copy`, `Cut`, `Paste`, `Select`, `Favourite`, `Copy Path`).
  - **Phone Layout (`kitfs::ui::LayoutMode::Phone`)**: Portrait-friendly full-width list with tap navigation, pixel-smooth vertical dragging and decelerating flick momentum (touch again to stop without opening an item), top-left **`< BACK`** button, **hold finger (`~0.45s`)** on any file/folder to open the bottom **Context Actions Sheet** (with `Open With...`, `Extract`, Copy/Cut/Paste, visual progress bar & haptic buzz), and a floating bottom bar for **Multi-Select** and **Paste Here**.
  - Auto-detects Apple TV / Android TV vs iOS / Android phones, and adapts live on desktop when resizing the window or using `--phone` / `--tv`.
- **Network & Local File Management**:
  - **LAN Server Auto-Discovery**: Finds local **SMB**, **WebDAV/WebDAVS**, and **FTP/FTPS** servers automatically via Bonjour/mDNS and fast subnet probing.
  - **Encrypted Saved Credentials**: Save server logins once (`0600` vault) for seamless auto-reconnect.
  - **Folder Favourites**: Pin folders to appear right at the top of Page 1.
  - **Full File Operations**: Copy, Cut, Paste (cross-protocol transfers, Merge / Overwrite conflict resolution), Multi-Select, Copy Path to OS clipboard, and non-blocking async progress indicators with Cancel.
  - **ZIP & RAR Support**: Built-in `.zip` and `.rar` archive inspection and extraction—both via the **Actions** menu (`Extract` and `Extract (Auto Subfolder)`) on TV & Phone and directly from the built-in **Archive Preview** modal (`EXTRACT`, `EXTRACT AUTO`).
- **MovieBlast Video Integration & `Open With`**:
  - **Default Video Viewer**: Tapping/opening video files (`.mkv`, `.mp4`, `.avi`, `.mov`, `.webm`, `.m4v`, `.ts`, `.m2ts`, `.wmv`, `.flv`, `.3gp`, `.mpg`, `.mpeg`) automatically launches **MovieBlast**—no manual setup in MovieBlast required.
  - **Automatic Remote Credential Transfer**: When opening a video on an SMB/WebDAV/FTP share, FileBlast securely transfers the share's credentials and filename encoding directly to MovieBlast (via an explicit Android Intent to `com.movieblast.app` or a `0600` one-shot handoff file deleted immediately on read on desktop) plus a localhost HTTP Range fallback stream if MovieBlast lacks native support for a protocol.
  - **`Open With` Action**: Available in the **right-click menu** (desktop), **Actions Rail** (TV), and **Long-Press Context Actions Sheet** (Phone) on any file to choose another installed app—streaming remote files over localhost HTTP without ever sharing credentials with third-party apps.
- **Built-in File Preview & Details**:
  - Opening text, code, config, markdown, or subtitle files opens a scrollable **Unicode Text Preview** (supports UTF-8 and legacy codepages like `cp1251` / `cp1253`).
  - Opening `.zip` or `.rar` archives opens an **Archive Contents Preview** showing the entry list, smart subfolder hint, and one-click **`EXTRACT`** / **`EXTRACT AUTO`** actions.
  - Opening any other file displays a **File Details** card with size, protocol, path, Copy Path, and **Open With System App**.
- **Cyrillic, Greek & Legacy Server Encodings**:
  - Full UTF-8 Cyrillic/Greek/Latin-Extended UI rendering plus configurable default and per-mount fallback filename encoding (`auto`, `cp1251`, `cp1253`, `koi8-r`, `iso-8859-7`, `cp1250`–`cp1257`).

## Controls

### Desktop (Mouse)

Right-click a file or folder for its actions at the pointer. Left-click an action to run it, or click outside the menu or press `Escape` to dismiss it. Left-clicking a row opens it or toggles selection. Holding the mouse button never opens the touch sheet, even in a narrow window or with `--phone`.

**Move to Recycle Bin** uses the local operating system's trash without a confirmation
dialog. It never silently switches to permanent deletion. **Delete Permanently...**
works on writable local/remote items and requires explicit confirmation, with Cancel
selected initially. Both actions support selections and folders.

A **Recycle Bin** source appears only when KitFS's native integration supports full
system-bin listing and restoration (Linux GIO/GVfs). It offers **Restore**,
**Restore All**, and confirmed permanent deletion. Restores never overwrite existing
files. On macOS, Move to Recycle Bin uses Finder's Trash, but browsing/restoring it
stays in Finder; FileBlast shows no private or partial bin. Native bin actions are
unavailable on Android/tvOS and builds without a native integration.

### TV Mode (Remote / Gamepad / Keyboard)
| Input | Action |
|---|---|
| `Up` / `Down` | Move through files & folders |
| `Right` | Enter Actions Rail (`Open With`, `Extract` / `Extract (Auto)` on `.zip`/`.rar`, plus `Copy`, `Cut`, `Paste`, `Select`, `Favourite`, `Copy Path`) |
| `Left` | Open Settings from the File List; return from Actions to files |
| `Enter` / `Space` / Gamepad `A` | Open folder/file (or toggle item in Select mode) |
| `Escape` / `Backspace` / Gamepad `B` | Go up / close modal / exit Select mode |
| `E` | Cycle default filename encoding (`Auto`, `CP1251`, `CP1253`, ...) |
| `H` | Toggle hidden files (`.*`) |
| `M` / `Tab` / Gamepad `Start` | Open or close KitFS Settings (Filename Encoding, Hidden Files) |
| `F` | Toggle Fullscreen |

### Phone Mode (Touchscreen)
| Gesture | Action |
|---|---|
| **Tap** | Open folder, preview file, or toggle selection in Select mode |
| **Drag vertically** | Scroll file list or text preview smoothly |
| **Hold finger (`~0.45s`)** on a file/folder | Open the bottom **Context Actions Sheet** (`Open With...`, `Extract Here` / `Extract (Auto Subfolder)` for `.zip`/`.rar`, plus Copy, Cut, Paste, Select Multiple, Favourite, Copy Path) |
| **Tap `< BACK`** | Go up one folder |
| **Tap top-right settings icon** | Open KitFS Settings for filename encoding and hidden files |

## Build & Test

Use matching KitFS v0.1 and Kit2D 0.8 checkouts beside FileBlast, or set
`FILEBLAST_KITFS_SOURCE_DIR` and `FILEBLAST_KIT2D_SOURCE_DIR`. For Android,
stage the launcher from that Kit2D checkout before the Gradle build:

```sh
cmake -DKIT2D_DEPENDENCY_DIR="$PWD/.deps" -DKIT2D_EXTENDED_IMAGES=OFF -P ../kit2d/cmake-modules/PrepareAndroid.cmake
```

Android builds enable KitFS's bundled curl/Mbed TLS backend for WebDAV/WebDAVS
and FTP/FTPS on both ARM ABIs. The first native configure downloads the pinned
dependencies. HTTPS uses the device's system CA certificates and verifies the
server hostname; untrusted/self-signed servers are rejected.

Both Add Source and reconnect sign-in put Username/Password before the primary
buttons, followed by Save credentials (checked by default). Advanced is collapsed
initially: Add Source keeps the optional label, SMB domain and filename encoding
there; reconnect sign-in exposes Advanced when an SMB domain is applicable.
Protocol and server/path remain visible in Add Source. Collapsing Advanced
preserves its values.

Build one universal debug APK for ARM64 (`arm64-v8a`) and ARM32 (`armeabi-v7a`):

```sh
cd android
./gradlew :app:assembleDebug
adb install -r app/build/outputs/apk/debug/app-debug.apk
```

For desktop builds, run from the repository root:

```sh
cmake -S . -B build
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

### Launch Examples

```sh
# Auto-detect (TV on wide/TV platforms, Phone on mobile/portrait)
./build/fileblast

# Preview Phone mode on desktop (480x860 portrait, right-click for actions)
./build/fileblast --phone

# Force TV mode (1280x720 landscape, D-pad & Actions Rail)
./build/fileblast --tv

# Pre-mount shares and set default Cyrillic filename encoding
./build/fileblast --mount "NAS=smb://192.168.1.50/Files" --fs-encoding cp1251
```

## License

FileBlast is licensed under the [MIT License](LICENSE).
