<h1 align="center">
  <img src="docs/images/ray-banner.webp" alt="Ray — Your desktop, on speed dial. Meta + Space opens the launcher with your suggested apps." width="100%">
</h1>

<p align="center">
  <strong>Ray is a keyboard launcher for KDE Plasma 6 on Wayland only.</strong><br>
  Find a lost PDF, launch an app, or run that script whose path you can never remember.
</p>

<p align="center">
  <a href="https://github.com/hirusha-adi/ray/releases/latest"><strong>Download Ray</strong></a> ·
  <a href="#install">Install</a> ·
  <a href="#searches-to-try">Try a search</a> ·
  <a href="#kde-integrations">KDE integrations</a> ·
  <a href="#bash-shortcuts">Bash shortcuts</a> ·
  <a href="#controls">Controls</a> ·
  <a href="#history-and-privacy">Privacy</a>
</p>

## Give your mouse a break ☕

While your tea steeps, try three tricks. For each one, press <kbd>Meta</kbd> + <kbd>Space</kbd>, type the query and hit <kbd>Enter</kbd>.

| Type this | What happens |
| --- | --- |
| `remind 3m Rescue the tea` | Ray sends you a desktop notification in three minutes. |
| `15% of 85` | Ray copies `12.75` to your clipboard. Paste it straight into your spreadsheet. |
| `note Buy more Earl Grey` | A new Markdown note lands in `Documents/Ray/`. |

<details>
<summary><strong>Bonus round · Can you spell Dolphin with one letter?</strong></summary>

Search for `dolphin`, select the app and press <kbd>Ctrl</kbd> + <kbd>K</kbd>. Type `d` and hit <kbd>Enter</kbd> to save your quick key.

Now open Ray, type `d` and press <kbd>Enter</kbd>. You can give your favourite apps and actions their own quick keys, too.

</details>

## Install

**KDE Plasma 6 on Wayland only.** Ray uses KWin and Plasma services. X11 sessions and other desktop environments are unsupported.

Choose **one** x86-64 download from the [latest release](https://github.com/hirusha-adi/ray/releases/latest). The two `.deb` packages target different library versions. On Ubuntu, enable Universe first.

| Native package | Run from the download folder |
| --- | --- |
| Debian 13 | `sudo apt install ./ray-launcher_0.1.0_debian13_amd64.deb` |
| Ubuntu 26.04 | `sudo apt install ./ray-launcher_0.1.0_ubuntu26.04_amd64.deb` |
| Arch Linux | `sudo pacman -U ./ray-launcher-0.1.0-1-x86_64.pkg.tar.zst` |
| Arch Linux, gzip | `sudo pacman -U ./ray-launcher-0.1.0-1-x86_64.pkg.tar.gz` |

Download `SHA256SUMS` alongside your file and run `sha256sum --check --ignore-missing SHA256SUMS` to check it before installation. Both pacman archives contain the same package. GitHub’s **Source code** archives are for building from source.

After installing a native package, open **Ray** from Plasma’s application menu or run `ray --show`.

### Try the AppImage

Save `Ray-0.1.0-x86_64.AppImage` somewhere you plan to keep it, especially if you enable **Start at login**. In that folder, run these commands as your regular user.

```sh
chmod +x Ray-0.1.0-x86_64.AppImage
./Ray-0.1.0-x86_64.AppImage --show
```

The AppImage bundles Qt and KDE libraries. It targets Debian 13 or newer systems with glibc 2.39+ and a recent C++ runtime. It still needs a KDE Plasma 6 Wayland session. Install `qalc` for calculations and unit conversions, and `ffmpeg` for video previews. If FUSE is unavailable, try `./Ray-0.1.0-x86_64.AppImage --appimage-extract-and-run --show`.

<details>
<summary>Build and install a native package from source</summary>

Run these commands as your regular user on **Arch Linux**, **Debian 13** or **Ubuntu 26.04** with Plasma. On Ubuntu, enable Universe first. The installer asks your package manager for missing dependencies, builds Ray, runs the tests and installs a native package.

```sh
git clone https://github.com/hirusha-adi/ray.git
cd ray
./tools/package --install
/usr/bin/ray --show
```

</details>

### First launch

Ray opens over your desktop. Press <kbd>Meta</kbd> + <kbd>Space</kbd> (Win+Space) to hide it or bring it back. If another app owns that shortcut, pick a new one under **System Settings → Keyboard → Shortcuts → Ray**.

**Want Ray waiting for you at login?** Press <kbd>Ctrl</kbd> + <kbd>,</kbd> and enable **Start at login**. Use `--background` to start Ray in the tray with the launcher hidden.

<details>
<summary>Other distributions and upgrades from a local build</summary>

Use an up-to-date Arch system. Other Debian derivatives need Qt 6.8+, KDE Frameworks 6.13+ and LayerShellQt 6.3+ in their repositories. Debian 12 and Ubuntu 24.04 ship older desktop stacks.

When switching from a local build, disable **Start at login** in the old instance and quit it with `ray --quit`. A previous `~/.local/bin/ray` can take precedence over `/usr/bin/ray`. Check `command -v ray` and remove the old installation using its CMake install manifest. You can re-enable **Start at login** in the new instance. Your settings, history and scripts carry over.

</details>

Prefer to [build a package](#build-packages) or [run from source](#development)?

## Searches to try

**Your flight is boarding. Where’s that PDF?** Type `~/Downloads/*.{pdf,epub}` to find your boarding pass and a book for the flight. Select a PDF and press <kbd>Ctrl</kbd> + <kbd>Space</kbd> to peek at the first page.

<p align="center">
  <img src="docs/images/file-search.png" width="620" alt="Ray finds Boarding Pass.pdf, a rail map, a camera manual and two ebooks in Downloads.">
</p>

In **All**, **Search the web** jumps to the top when Ray finds only partial matches. Ray builds web links locally and opens them in your browser when you choose one. To search files only, press <kbd>Ctrl</kbd> + <kbd>2</kbd> and try a [filename pattern](#unix-style-patterns).

<details>
<summary><strong>Open the cheat sheet for maths, maps, reminders and more</strong></summary>

| Type | Examples |
| --- | --- |
| Apps and system | `dolphin`, `/settings display`, `/windows`, `/actions screenshot` |
| Files | `~/Downloads/`, `kind:pdf report`, `/images coast`, `pdfs from yesterday`, `in:Documents ext:md -draft` |
| Metadata | `author:"Alex Doe"`, `modified:>=2026-01-01`, `tag:important`, `contains:"meeting notes"`, `from:alex to:sam` |
| Math | `15% of 85`, `√144`, `sin(90°)`, `=sqrt(81) × 5 + sin(π/2)` |
| Conversions | `5 miles in km`, `32°F in Celsius`, `100 USD to AUD`, `10am UTC to London` |
| Time and language | `time in Tokyo`, `in 3 weeks`, `define aurora`, `synonyms for quick` |
| Actions | `note Buy milk`, `random 1 100`, `upper hello`, `email alex@example.org Meeting`, `nowplaying` |
| Reminders | `timer 5m`, `remind 10m check oven`, `/reminders`, `cancel timer` |
| Other local sources | `/contacts Alex`, `/events picnic`, `/bookmarks`, `/tabs`, `/browserhistory kde` |
| Browser results | `weather Melbourne`, `flight QF19`, `stock AAPL`, `maps Sydney`, `translate hello to French` |

- To search compatible files, select an app, press **Tab**, and choose **Find files for …**. Ray uses the file types advertised by the app. Open a folder’s actions to narrow the search to that folder.
- Preview supports plain text, images, the first page of a PDF and a still frame from video. Other files show metadata. Image actions include removing a solid backdrop into a new PNG. The original is preserved.
- Calculations use a constrained offline Qalculate process. Currency rates come from the installed data files. Check the date in the result before relying on a conversion.
- For local English definitions run `tools/install-wordnet.sh` once. This optional download verifies and installs [Princeton WordNet 3.1](https://wordnet.princeton.edu/) and its [license](https://wordnet.princeton.edu/license-and-commercial-use) in the user data directory.
- Notes are new Markdown files in the KDE Documents directory under `Ray/`. Email, telephone and SMS actions hand off to installed handlers. Reminders use desktop notifications. Ray needs to be running for timely alerts and checks overdue reminders when it starts.

</details>

## KDE integrations

**Back from Iceland with 1,200 photos?** Find the folder and press <kbd>Tab</kbd>. Pick **Browse in Gwenview** to relive the trip or **Analyze with Filelight** to find out where your disk space went.

<p align="center">
  <img src="docs/images/folder-actions.png" width="620" alt="Actions for the Iceland folder with Browse in Gwenview selected, alongside Dolphin, Konsole, Filelight and Preview.">
</p>

Press <kbd>Ctrl</kbd> + <kbd>,</kbd>, open **Integrations** and choose the features you want. **Save** applies changes immediately. **Cancel** discards them. Installed integrations start enabled, and Ray keeps existing Klipper and browser preferences. Turning off an integration leaves the application available in Apps.

<details>
<summary><strong>See what each KDE app can do in Ray</strong></summary>

| App | How to use it |
| --- | --- |
| Dolphin | Type `/places` to browse visible local Places. Try `/places work` or `/places *projects*`. **Ctrl+R** reveals a selected file. |
| Kate | Type `/sessions` or `/kate work` to reopen a saved session. Press **Tab** on a text file for **Edit in Kate**. |
| Konsole | Type `/profiles` or `/konsole dev` to launch a saved profile. **Tab → Open in Konsole** uses the selected folder or a file’s parent folder. |
| Gwenview and Filelight | Press **Tab** on a folder to browse its images or analyze disk usage. Images also offer **View in Gwenview**. |
| Spectacle | Type `screenshot` and choose **Copy region to clipboard**. Select the area after Ray hides. Other capture and recording actions come from Spectacle’s desktop entry. |
| KWin and Yakuake | Type `overview` for KWin Overview, `/windows` to switch windows, or `dropdown` to toggle Yakuake. |
| System Settings | Search panels directly, for example `/settings display`. |
| Klipper and Plasma Browser Integration | Use `/clipboard`, `/tabs`, `/bookmarks` or `/browserhistory kde`. Browser features need the Plasma browser extension and its permissions. |
| Media players | Use `nowplaying`, `playpause`, `next` or `previous` with an MPRIS player. |
| Contacts and calendars | Use `/contacts` and `/events` for exported files and supported local KDE data. |

Dolphin Places respects folder exclusions and **Files and folders**. It skips devices and remote locations. Session, profile, window and browser results depend on the corresponding KDE search plugins. You can also select Dolphin, Kate or Konsole in Apps and press **Tab** to browse saved entries.

</details>

## Bash shortcuts

**Those photos deserve a backup.** Already have a script for that? Give it a short name like `@backup`. Type `@` to see all your shortcuts.

<p align="center">
  <img src="docs/images/bash-shortcuts.png" width="620" alt="Typing @ lists four example Bash shortcuts and their script paths for backup, deploy, focus and publish.">
</p>

1. Press <kbd>Meta</kbd> + <kbd>Space</kbd>, type an unused name such as `@backup` and choose **Set up `@backup`**. You can also open **Settings → Scripts**.
2. Use **Browse…** to choose a script you trust or enter its path, such as `~/Scripts/backup.sh`, then save. The file must be readable and can have spaces in its name. Bash reads the file directly, so it needs no executable bit.
3. Type `@backup` in **All** or **Actions**. Press <kbd>Ctrl</kbd> + <kbd>Space</kbd> to preview the script or <kbd>Enter</kbd> to run it with your account’s permissions. On a partial match, Enter completes the name first.

<details>
<summary>Editing shortcuts, script names and background jobs</summary>

Press **Tab** and choose **Edit shortcut** to change the mapping. To remove one, click **×** in **Settings → Scripts** and save. The file stays on disk.

Names are case-insensitive. After `@`, use up to 64 ASCII letters, digits, dots, underscores or hyphens, starting with a letter or digit. The search box accepts the shortcut name alone. Ray passes only the configured path to `/usr/bin/bash` and runs it in the file’s directory.

Scripts run in the background without a terminal. Ray discards standard output and standard error, and reports launch failures and nonzero exit codes. Redirect output in the script if you want a log. Ray manages up to 16 running scripts. Quitting Ray can interrupt them. History records the shortcut name when enabled, and revisiting an entry restores the query without executing it.

</details>

## Controls

Ray lives in the Plasma system tray and stays out of the taskbar. Plasma controls whether the tray icon is visible. Open **Settings** with <kbd>Ctrl</kbd> + <kbd>,</kbd> to adjust the glass tint over KWin’s live blur, switch to a flat appearance, choose search sources or exclude folders. You can also switch to flat from the tray menu.

| Keys | What happens |
| --- | --- |
| Meta+Space | Show or hide Ray |
| Ctrl+, | Open Settings |
| ↑ / ↓ | Select the previous or next result, wrapping at either end |
| ← / → | Cycle tabs both ways when the search box is empty |
| Alt+← / Alt+→ | Cycle tabs while editing a query |
| Ctrl+0 through Ctrl+5 | All, Apps, Files, Actions, Clipboard, History |
| Enter or double-click | Open the result, launch an app, perform an action or copy an answer |
| Tab or right-click | Show actions for the selected item, including application-specific actions |
| Ctrl+K | Assign a short key to an app or action. Save an empty key to remove it |
| Ctrl+Space | Preview the selected item. Space also works on a file selected with the arrows |
| Ctrl+R | Select a file in Dolphin when its integration is enabled |
| Ctrl+C / Ctrl+Shift+C | Copy a result or its file path when no text is selected |
| Esc | Leave preview, actions, settings or a tab, then dismiss Ray |

Drag a file out to copy it. Drag the search icon or footer to reposition the overlay. The bottom-right handle resizes it. Settings can reset the size.

## Unix-style patterns

Type a pattern directly into **All**, or press **Ctrl+2** to restrict it to files and folders. Patterns match the whole name, including any extension. Ray ignores case and common accents. Plain text keeps its usual fuzzy search.

| Pattern | Matches |
| --- | --- |
| `*est` | Names ending in `est`, including `test` and `crest`. Use `*est.*` for `test.md` |
| `{t,cr}est` | Exactly `test` or `crest` |
| `[a-c]def` | `adef`, `bdef` or `cdef` |
| `[!a-c]def` | One character outside that range, followed by `def` |
| `photo-??.jpg` | Exactly two characters between the dash and the extension |
| `part-{01..05}.txt` | Numbered files from `part-01.txt` to `part-05.txt` |
| `~/Downloads/*.{pdf,epub}` | PDFs and EPUBs directly inside Downloads |
| `~/Projects/**/src/*.cpp` | C++ files directly inside any matching `src` directory under Projects |
| `in:Documents *.pdf -*draft*` | PDFs anywhere in Documents with `draft` excluded from their names |

Use `**/` for zero or more directory levels. Relative paths start from home or the selected `in:` folder. To include a dotfile, begin its pattern with a dot, as in `~/Projects/.*`. Broad searches skip hidden directories. Specify the directory explicitly to look inside it.

Group spaces with quotes, as in `name:"* final.pdf"`, or escape a space with a backslash. Type `\*est` to match a literal asterisk. Ray evaluates patterns locally without running a shell.

Patterns also work for apps, actions, reminders, clipboard items and Ray history. In **All**, `2*3` still calculates six, `note *idea*` keeps the asterisks, and `search what?` offers a web search. In **Files**, `2*3` matches names like `2023`.

## History and privacy

**What was that file I opened yesterday?** Press <kbd>Ctrl</kbd> + <kbd>5</kbd> to see selected results and actions with timestamps. Type to filter, then press <kbd>Enter</kbd> to revisit a search. Ray waits for you to choose an action again.

- **History is on by default.** Ray can record filenames, searches and result titles. It omits clipboard text, text transformations, draft contents, reminder text and browser history details.
- **You control what stays.** Turn off **Settings → Record Ray history** to pause recording. Pausing or excluding a folder leaves existing entries intact. **Clear history** erases all Ray activity, including entries outside the current filter.
- **Suggestions have separate controls.** Use **Learn from selections** to control ranking and **Reset ranking** to clear the counts stored under hashed result IDs.
- **Clipboard and browser history stay with their apps.** Ray reads Klipper history only in the Clipboard tab or its search scope. Browser history requires the Plasma browser extension and an explicit `/browserhistory` search. To hide web links, turn off **Settings → Web search links**.

| Data | Default location |
| --- | --- |
| Settings, script paths, quick keys and hashed usage counts | `~/.config/Ray/ray.conf` |
| Activity log, unencrypted and owner-only | `~/.local/share/ray/history.sqlite` |
| Pending timers and reminders | `~/.local/share/ray/reminders.json` |
| Optional dictionary | `~/.local/share/ray/wordnet/` |
| Optional login entry | `~/.config/autostart/io.github.hirusha_adi.ray.desktop` |

XDG directory overrides apply. To remove Ray, disable **Start at login**, clear History if desired and quit Ray. Use `sudo pacman -R ray-launcher` on Arch or `sudo apt remove ray-launcher` on Debian and Ubuntu. For the AppImage, delete the downloaded file. For a per-user CMake install, remove the files listed in that build’s `build/install_manifest.txt`. User data is retained.

See [Spotlight feature coverage](docs/spotlight.md) for the research, platform differences and search limits.

## Build packages

| Command | Result |
| --- | --- |
| `./tools/package` | Build and test using the dependencies already installed. |
| `./tools/package --deps` | Install missing build dependencies, then build and test. |
| `./tools/package --container arch` | Build an Arch `.pkg.tar.zst` in Docker. |
| `./tools/package --container debian` | Build a Debian 13 `.deb` in Docker. |
| `./tools/package --container ubuntu` | Build an Ubuntu 26.04 `.deb` in Docker. |
| `./tools/appimage` | Turn the Debian 13 package into an x86-64 AppImage in `dist/appimage/`. |

The package and its SHA-256 checksum go in `dist/<distribution>[-<version>]/`. Container builds require Docker with Buildx and leave host packages alone. Each build uses a snapshot of the current working tree, including local source edits. Set `CMAKE_BUILD_PARALLEL_LEVEL` to change the default of four build jobs.

For the AppImage, run `./tools/package --container debian` first. Install [appimagetool](https://github.com/AppImage/appimagetool) on your PATH or set `APPIMAGETOOL` to its executable path. The build uses Docker with Buildx. Set `APPIMAGE_RUNTIME` to a local [x86-64 runtime](https://github.com/AppImage/type2-runtime) to use it instead of the automatic download.

To install an existing package, choose the directory matching your distribution and architecture. The Debian and Ubuntu packages use different library versions even when their filenames match. From that directory, verify the checksum and install the matching file. Adjust the version and architecture in these examples as needed.

```sh
# Arch Linux
sha256sum -c ray-launcher-0.1.0-1-x86_64.pkg.tar.zst.sha256 &&
    sudo pacman -U ./ray-launcher-0.1.0-1-x86_64.pkg.tar.zst

# Debian or Ubuntu
sha256sum -c ray-launcher_0.1.0_amd64.deb.sha256 &&
    sudo apt install ./ray-launcher_0.1.0_amd64.deb
```

## Development

With the build dependencies installed, you can also build and run directly.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$HOME/.local"
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
./build/ray --background
```

For an optional per-user install, run `cmake --install build` and include `~/.local/bin` on the Plasma session’s PATH. The first instance owns a session D-Bus name. Subsequent commands control that instance. Quit it before launching a newly built version.

```sh
ray --show
ray --toggle
ray --hide
ray --settings
ray --status
ray --quit
```

## License

Ray is released under the [MIT License](LICENSE). Copyright © 2026 Hirusha Adikari.

The optional WordNet dictionary has its own [license](https://wordnet.princeton.edu/license-and-commercial-use).
