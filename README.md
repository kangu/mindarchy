# Mindarchy

[![Built for Omarchy: App](https://raw.githubusercontent.com/tcballard/omarchy-badges/75975e5b5bf75e7ede3764bcd2950046f7abfe2c/badges/v1/omarchy-app.svg)](https://github.com/tcballard/omarchy-badges)

**Mind mapping, at home on Omarchy. Also available for macOS and Windows.**

**Website:** [mindarchy.xyz](https://mindarchy.xyz)

[![Mindarchy showing a bookshop mind map in the Forest theme, with the toolbar and inspector visible](assets/screenshots/mindarchy-forest.png)](https://mindarchy.xyz)

Mindarchy is an open-source desktop application for turning ideas into connected thoughts, practical plans, and next actions. Capture a rough outline, arrange it visually, and keep the result in local files you control.

Built with Qt Quick and C++20, Mindarchy puts Omarchy first while developing a thoughtful experience on macOS and Windows. The goal is to make choosing Linux easier by bringing care, polish, and portable workflows to everyday applications.

Mindarchy is under active development. Platform builds and individual features continue to receive testing and refinement.

## Install the Omarchy binary

If you installed Mindarchy through the Omarchy repository, update it with the rest of your system. When Omarchy reports a newer Mindarchy package, choose **Update available** to review the version and open the system updater. Save your work first, as this updates the whole system.

<details>
<summary>See the Omarchy update notice and confirmation</summary>

The notice moves to the toolbar when the branch outline is closed. **Later** closes the prompt without starting an update. These screenshots show a test package revision.

| Branch outline | System update confirmation |
| --- | --- |
| ![Update available at the bottom of the branch outline](assets/screenshots/mindarchy-omarchy-update.png) | ![Mindarchy explains the full system update and offers Later or Open system updater](assets/screenshots/mindarchy-omarchy-confirm.png) |

</details>

For standalone downloads from GitHub, Mindarchy 0.1.13 and later offer **Help → Check for Updates… → Download and Install** when a map is open.

On x86_64 or ARM64 (aarch64) Omarchy with Qt 6.12 or newer available from your system repositories, run this in Bash to install Mindarchy 0.1.17. It downloads the package for your machine, checks its SHA-256, and lets pacman install the application and its runtime dependencies.

```bash
(
  set -eu
  cd "$(mktemp -d)"
  package="mindarchy-0.1.17-1-$(uname -m).pkg.tar.zst"
  release=https://github.com/kangu/mindarchy/releases/download/v0.1.17
  curl -fLO "$release/$package"
  curl -fLO "$release/SHA256SUMS"
  sha256sum --check --ignore-missing SHA256SUMS
  sudo pacman -U --needed "./$package"
)
```

Run `mindarchy --version` to verify the installation. Open **Mindarchy** from the application launcher or run `mindarchy` in a terminal. See [GitHub Releases](https://github.com/kangu/mindarchy/releases) for other versions and platforms. To run your own collaboration service, [set up Mindarchy Share](#host-your-own-sharing-server).

## What you can do

- **Think at keyboard speed.** Create children and siblings, edit rich text, navigate branches, and reorganize ideas with undo and redo.
- **Arrange your thoughts.** Choose horizontal, vertical, or compact layouts. Use automatic placement or position branches manually. In manual mode, folding and expanding keep parents and surrounding branches anchored.
- **Turn plans into action.** Add tasks with branch progress, notes, and calendar nodes. Start with weekly task lists or meeting templates containing notes, decisions, and actions.
- **Connect the context.** Link related branches, embed images, and attach references to websites and local files.
- **Find your thread.** Search titles, notes, and calendar entries. Focus on a branch while keeping its place in the larger map.
- **Make the map yours.** Apply themes with bundled fonts, customize node shapes and colors, and adjust text and connector styles. Choose from five [artistic branch styles](docs/artistic-branch-styles.md), with palettes that adapt to light and dark canvases, or from three [space connections](docs/space-and-omarchy-themes.md) that dock beside each topic.
- **Keep your work together.** Open documents in tabs or separate windows, copy entire branches between maps, and paste indented text or Markdown lists as a hierarchy.
- **Keep your files.** Save readable `.omm` documents, reopen them across platforms, and export PNG images.

## Platforms

| Platform | Desktop experience |
| --- | --- |
| **Omarchy / Linux** | Wayland support, a shell that follows Omarchy theme changes, desktop file associations, and a native Arch package workflow. |
| **macOS** | Native application menus and window controls, system file dialogs, Finder integration, Quick Look previews, and installer tooling. |
| **Windows** | Native file dialogs, integrated window controls, Explorer file associations, and a per-user installer targeting Windows 11 x64. |

On Omarchy, new documents default to the Omarchy theme. Other platforms default to Porcelain. Existing documents retain their chosen theme; system theme changes affect the application shell independently of the map.

Windows ARM64 currently uses the x64 build through emulation. Native ARM64 Windows builds are not available. Linux desktop integration outside Omarchy depends on the compositor and file manager.

## Get started

After installing Mindarchy, create a blank map or open the [welcome map](examples/Welcome.omm). The [sample collection](examples/refined-themes) includes maps in several themes, and [space themes](examples/space-themes) shows the five space themes with their connections.

1. Name the central idea.
2. Press **Tab** to add a child or **Enter** to add a sibling.
3. Add notes, tasks, dates, images, or links using the inspector.
4. Arrange the branches, connect related ideas, and fold details when you want an overview.
5. Save your map as an `.omm` document.

Use **File → Open Recent** in the toolbar to reopen one of the last 15 local maps. Each entry shows a preview and its folder. Missing files stay visible but disabled. **Clear Menu** clears the history from both File menus and the welcome screen without deleting any files.

Select **Help → Keyboard Shortcuts** for the full reference. On Omarchy, the application menu is in the header. On Windows, press **Alt** to reveal the menu bar.

| Action | Linux / Windows | macOS |
| --- | --- | --- |
| Add child / sibling | Tab / Enter | Tab / Return |
| Edit selected title | Ctrl+Enter or F2 | Cmd+Return or F2 |
| Fold / expand branch | Alt+F | Option+F |
| Find in map | Ctrl+F | Cmd+F |
| Focus selected branch | Ctrl+Shift+F | Cmd+Shift+F |
| Connect two selected nodes | Ctrl+L | Cmd+L |
| Copy / paste branches | Ctrl+C / Ctrl+V | Cmd+C / Cmd+V |
| Save document | Ctrl+S | Cmd+S |
| New tab | Ctrl+T | Cmd+T |
| Welcome in a new window | Ctrl+N | Cmd+N |
| Close active tab | Ctrl+W | Cmd+W |
| Next / previous tab | Ctrl+Tab / Ctrl+Shift+Tab | Control+Tab / Control+Shift+Tab |
| Undo | Ctrl+Z | Cmd+Z |

The tab bar appears when a window contains two or more mindmaps and hides again when only one remains. Tabs sit below the toolbar, between any open sidebars, with the same styling and behavior on every platform. Drag tabs to reorder them, or use a tab’s context menu to move it into a separate window. Tab commands also work from text fields; an invalid title edit must be corrected before switching, and modal dialogs temporarily block tab commands.

Canvas shortcuts apply when a text field is not being edited. Typing with a text or task node selected replaces its title; use the edit shortcut to modify the existing text. **+** / **=** and **−** still zoom when a node is selected. Hold **Space** and drag to pan. Trackpad scrolling pans the canvas.

## Your documents

Mindarchy works locally without an account. An `.omm` file is a versioned UTF-8 JSON document containing the map's structure, content, embedded images, and styling. The same document format is used on all desktop platforms.

Use **Save** to write changes to the document. Session recovery stores separate local snapshots; it does not replace explicitly saving or backing up your files.

Images added to nodes are embedded in the document. Files added through **Links & Resources** remain external references. Move those files with the map to keep links usable on another computer. Web links open in your default browser only when you choose to open them.

**Export PNG** captures the current canvas viewport. Fit the map into view before exporting a full visible overview. You can also render a saved document from the command line:

```sh
mindarchy --render-preview Project.omm --preview-output Project.png
```

This command assumes the executable is on your PATH. For an uninstalled build, use its executable path instead.

Mindarchy saves maps in its own `.omm` format. You can paste indented text and Markdown lists into a map. Direct import of other applications' proprietary mind-map files is not currently supported.

## Sharing a map

Maps stay on your device until you share them. Choose **Share**, sign in, enter a username and pick **Can edit** or **Can view**. **Share and invite** uploads the map and creates the invitation. The other person must have signed in to the same server at least once.

With Mindarchy Share 0.1.16 or later, offline recipients get the invitation when they sign in or reconnect. From Welcome, choose **Review invitation**, check the sender and permission, then choose **Accept**. Invitations stay in **Shared maps** for seven days.

On an older server, choose **Copy code** and send it privately to the recipient. They can open **Shared maps → Use invitation code…**, paste the code and choose **Accept**. See [sharing controls](docs/controls.md#sharing) for permissions, sync status and server settings.

## Host your own sharing server

**Mindarchy Share** is an optional, standalone Linux server. Both editions give people the same sign-in, offline invitations, viewer and editor roles, presence and live editing. Only the server administrator chooses the database.

Download the archive and checksum for your server's CPU. Each archive contains both options.

| Server CPU (`uname -m`) | Download | Checksum |
|---|---|---|
| `x86_64` | [Linux x86-64](https://github.com/kangu/mindarchy/releases/download/v0.1.16/mindarchy-share-linux-amd64.tar.gz) | [SHA-256](https://github.com/kangu/mindarchy/releases/download/v0.1.16/mindarchy-share-linux-amd64.tar.gz.sha256) |
| `aarch64` or `arm64` | [Linux ARM64](https://github.com/kangu/mindarchy/releases/download/v0.1.16/mindarchy-share-linux-arm64.tar.gz) | [SHA-256](https://github.com/kangu/mindarchy/releases/download/v0.1.16/mindarchy-share-linux-arm64.tar.gz.sha256) |

[Verify and unpack the archive](backend/selfhost/README.md#1-unpack-on-your-server), then run **one** setup command from the extracted `mindarchy-share` directory.

| Edition | Setup command | Storage |
|---|---|---|
| **Lite** | `./share setup lite` | Embedded SQLite on a local disk. No separate database service. |
| **Full** | `./share setup full` | Private CouchDB managed by Docker Compose. You can also [use an existing CouchDB](backend/selfhost/README.md#use-an-existing-couchdb). |

Create a separate account for each person and start the server.

```sh
./share add-user alice
./share add-user bob
./share serve
```

The server listens on `127.0.0.1:8080`. Follow the [self-hosting guide](backend/selfhost/README.md) to enable HTTPS and WebSockets, run at boot, and back up your data. In Mindarchy, choose **Share → Change server… → Custom address…** and enter your HTTPS address. Everyone should sign in once before you send invitations.

To [build the standalone packages](backend/README.md#make-a-distributable-package) from this repository, run `python3 backend/package.py`. The archives and checksums are written to `dist/share-server/`.

## Build from source

Run the following commands from the repository root. CMake is the common build entry point.

Quick variant for building specific OS:

```bash
VERSION=0.1.0 ./scripts/build_macos.sh
./scripts/build_omarchy.sh --release
WINDOWS_QT_DIR='C:\Qt\6.11.2\msvc2022_64' ./scripts/build_windows.sh
./scripts/build_all.sh
```

macOS uses the existing build/test/DMG+PKG workflow, unsigned by default. Set `MACOS_SIGN=1` for signing with the existing release credentials; extra arguments such as `--qt` and `--arch` pass to the release tool. Output: `dist/macos/`

### Requirements

- CMake 3.21 or newer.
- A C++20 compiler: GCC, Clang, or MSVC.
- Qt 6.6 or newer with Core, Gui, Qml, Quick, QuickControls2, Test, and Network. Current development uses Qt 6.11.2.
- A build tool such as Make or Ninja.

macOS also requires Xcode command-line tools. Windows requires Visual Studio 2022 C++ Build Tools, the Windows SDK, and a matching MSVC x64 Qt kit.

### Omarchy / Arch Linux

Install the build dependencies:

```sh
sudo pacman -S --needed base-devel cmake qt6-base qt6-declarative qt6-svg qt6-wayland qt6-websockets libsecret
```

Build and run:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
./build/mindarchy
```

On Omarchy, the first graphical launch adds Mindarchy's Papercraft and Arcade templates to `~/.config/omarchy/icons/` and keeps any existing custom icons. The launcher, dock and window icon follow theme and icon set changes. Choose **Original** in Omarchy's icon picker to use the green artwork.

To rebuild the standalone GitHub download, run the packaging script as a regular user on Omarchy or Arch.

```sh
bash scripts/build_omarchy.sh --release
```

The script writes the package to `artifacts/omarchy`. To package a development checkout, omit `--release` and supply the intended version in `VERSION`.

Standalone builds include the GitHub updater by default. The [Omarchy repository recipe](https://github.com/omacom/omarchy-pkgs/pull/7006) passes `-DMINDARCHY_OMARCHY_UPDATES=ON` to CMake. This excludes the GitHub updater and installer from the executable. At startup and every 15 minutes, Mindarchy asks pacman which upgrades are pending in the local package databases. The notice appears only for `omarchy/mindarchy`. Choosing **Open system updater** opens Omarchy’s interactive system update in a terminal.

### macOS

Install the required Qt modules, then set `QT_PREFIX_PATH` to your Qt kit directory. For example, a standard Qt 6.11.2 installation uses:

```sh
export QT_PREFIX_PATH="$HOME/Qt/6.11.2/macos"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$QT_PREFIX_PATH"
cmake --build build --parallel
open build/mindarchy.app
```

The Qt kit must support your target architecture.

### Windows

Install CMake, Ninja, the compiler toolchain, and Qt. Open an **x64 Native Tools Command Prompt for VS 2022**, start PowerShell from that prompt, and set the Qt path to your installation:

```powershell
$env:QT_PREFIX_PATH = 'C:\Qt\6.11.2\msvc2022_64'
$env:PATH = "$env:QT_PREFIX_PATH\bin;$env:PATH"
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$env:QT_PREFIX_PATH"
cmake --build build --parallel
& "$env:QT_PREFIX_PATH\bin\windeployqt.exe" --release --qmldir qml .\build\mindarchy.exe
.\build\mindarchy.exe
```

### Tests

Use the incremental development commands (reuse the same build directory):

```sh
python3 scripts/dev.py build   # App only; no tests or packaging
python3 scripts/dev.py check   # Fast, offscreen checks; leaves your desktop alone
python3 scripts/dev.py ui      # Opt-in offscreen UI suite
python3 scripts/dev.py full    # Full release checks; native tests open windows
```

Pass `--qt /path/to/Qt` when configuring a fresh build, or `--build-dir build` to choose the build directory. The macOS default is `build-macos`; other platforms use `build`. `scripts/test.sh` runs the fast checks. Test binaries are excluded from ordinary app builds. See [Development pipeline](docs/development-pipeline.md) for test selection and release policy.

## Build installers

Use the platform tools to build installers locally.

| Platform | Tool | Output |
| --- | --- | --- |
| Omarchy / Arch | [build_omarchy.sh](scripts/build_omarchy.sh) | Native package in `artifacts/omarchy`. |
| macOS | [release-macos.py](scripts/release-macos.py) | Application and installer artifacts with checksums and release metadata under `dist/macos`. |
| Windows | [release-windows.ps1](scripts/release-windows.ps1) | Per-user EXE installer and checksum under `artifacts/windows`. Requires Inno Setup. |

The macOS tool supports Developer ID signing and notarization. Windows signing requires publisher configuration. Unsigned development artifacts should be identified as such when distributed.

## Contribute

Bug reports, documentation improvements, platform testing, sample maps, and code contributions are welcome.

For a bug report, include the application version or commit, operating system, steps to reproduce, and the expected and actual behavior. A small example map or screenshot helps; remove private content and local file references before sharing it.

For a substantial feature or change in interaction, open an issue first to discuss the intended workflow. Keep pull requests focused, add regression coverage for behavior changes, and run the relevant test suites. Describe which platforms you tested.

The main source areas are:

| Directory | Responsibility |
| --- | --- |
| `src/` | Document engine, layout, rendering, input, persistence, and platform integration. |
| `qml/` | Application interface, inspector, menus, and dialogs. |
| `tests/` | Engine, canvas, interface, and platform tests. |
| `examples/` | Sample documents. |
| `scripts/` and `packaging/` | Build, installation, and release tooling. |

## License

Original Mindarchy code, documentation, and original assets are licensed under the **Apache License 2.0**. See [LICENSE.md](LICENSE.md) for the full terms and component-specific notices.

Qt, bundled fonts, icons, and other third-party components retain their respective licenses. Font notices are included in [assets/fonts](assets/fonts), and icon notices are in [qml/icons](qml/icons). Documents you create remain yours; using Mindarchy does not apply the application's license to your content.
