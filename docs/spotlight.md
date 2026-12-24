# Spotlight feature coverage on KDE Plasma Wayland

The baseline is Apple’s [macOS Tahoe feature list, page 6](https://www.apple.com/au/os/pdf/All_New_Features_macOS_Tahoe_Sept_2025_AU_Final.pdf#page=6), [Spotlight user guide](https://support.apple.com/en-gb/guide/mac-help/mchlp1008/mac) and [keyboard reference](https://support.apple.com/en-euro/guide/mac-help/mh26783/mac). The newer [Mac guide](https://support.apple.com/en-euro/guide/mac-help/mchlp1008/27/mac/27) also describes Siri AI and context actions.

| Spotlight capability | Ray implementation and limits |
| --- | --- |
| Global keyboard invocation and menu-bar access | [KGlobalAccel](https://api.kde.org/kglobalaccel.html) and a Plasma StatusNotifierItem. A layer-shell overlay follows the active output. Glass requests [KWin blur behind the panel](https://api.kde.org/kwindoweffects.html). |
| Ranked mixed search and suggestions | App names, initials, keywords, near matches, file names, recent documents and indexed content. Selected apps and actions can move up in ranking. No predictive model of other app usage. |
| Applications, Files, Actions, Clipboard | Separate browsable tabs, plus Ray History. Apps use a keyboard-oriented list. Files opens with recent compatible documents. |
| [Scopes and filters](https://support.apple.com/guide/mac-help/narrow-search-results-in-spotlight-mchl4d69efd3/mac) | Slash scopes, file types, dates, folders, metadata, quoted terms, AND, OR and exclusions. A file provider mounted as a local folder can be searched by path. Application scope uses MIME associations, which cannot expose arbitrary in-app data. |
| [Indexed documents and media](https://support.apple.com/en-ke/102321) | Baloo and local filenames. Text and metadata coverage depends on enabled indexing and installed extractors. There is no automatic OCR, face identification or semantic photo search. |
| Contacts, events, mail and messages | Exported vCards, calendars and .eml files are searchable. With libical 4 or libical 3 plus KContacts, Ray also reads local cards and calendars under the KDE data directories for contacts, KOrganizer and the first iCalendar resource. It does not access mail accounts, chat databases or iCloud. |
| KDE apps and workspaces | [Individual integration switches](../README.md#kde-integrations) control Dolphin Places, Kate sessions, Konsole profiles, Filelight, Gwenview, Spectacle, Yakuake and KWin. KDE search plugins and the installed applications supply these capabilities. |
| Windows, tabs, history and bookmarks | KWin and selected KRunner providers. Browser capabilities depend on Plasma Integration and its permissions. Browser history is only queried in the explicit browser-history scope. |
| [Quick actions and quick keys](https://support.apple.com/en-mo/guide/mac-help/mchl4953dfeb/mac) | Tab reveals actions. Ctrl+K assigns an alias. KDE desktop actions, settings, media controls, drafts, notes, text transformations, random numbers, reminders, timers and file actions are available. Complex app workflows, private menus and Apple Shortcuts are outside this integration. |
| Files, Quick Look and drag-out | Open, choose an app, copy file or path, reveal, drag, preview or link a file from a note. PDF and video previews are static. Background removal handles edge-connected solid colours on supported still images up to 16 megapixels. |
| Calculator, dates, conversions and dictionary | Local math, measurements, dated currency estimates, time zones and date arithmetic. Optional WordNet definitions and MyThes synonyms. Queries are bounded and unsupported calculator commands are rejected. |
| Internet answers | Weather, stocks, flights, sports, films, news, translation, maps and other explicit web searches open in the browser. Ray does not fetch live cards or remote suggestions as you type. |
| Clipboard | Search and recopy text from [Klipper’s session interface](https://github.com/KDE/plasma-workspace/blob/master/klipper/klipper.cpp). Open Klipper for rich content such as images. |
| [Result settings and privacy](https://support.apple.com/en-euro/guide/mac-help/mchl54d95e8a/27/mac/27) | Source switches, path exclusions, optional ranking and a separate searchable activity log. Arrow keys wrap results and never recall old queries. |
| Apple-specific integrations | No Siri, Apple Intelligence, iPhone Mirroring, FaceTime, Apple account data or native Apple App Intents. Phone and message links require local handlers. Now Playing uses MPRIS metadata, without identifying audio from a microphone. |

## Responsiveness and boundaries

The GUI ranks cached applications immediately. Worker replies carry query generations so superseded results cannot replace newer ones. The 24 ms file debounce lets a typing burst settle. A reusable file process isolates Baloo and filesystem work and exits after 20 seconds idle. Queries have a three-second watchdog. Browser and desktop runners start after 35 ms. Broad web fallback waits 175 ms to let local results arrive.

File queries merge at most three OR clauses and display up to 32 results. Ordinary text queries limit Baloo hits per pass to 120. A breadth-first name cache supplements the index with up to 12,000 entries or 45 ms of work. With indexing disabled the fallback uses up to 50,000 entries or 200 ms. Ray honours explicit exclusion paths, including canonical paths through symlinks.

[Unix-style patterns](../README.md#unix-style-patterns) use local filename matching. The file worker reads indexed paths in cancellable pages of 65,536 entries, with a 1.9 second scan budget. It can reuse up to 64 MiB of filename data for 20 seconds and checks that results are still accessible before showing them. A wildcard confined to the last part of a direct path such as `~/Downloads/*.pdf` reads that directory directly. Large trees can yield partial results. Use a specific path or `in:` to narrow a search.

Patterns are limited to 512 characters, 128 expanded alternatives and 12 brace expansion steps per branch. Ray rejects patterns exceeding these limits. Explicit dotfile matching uses the local directory scan. Recursive searches skip hidden subdirectories.

The test suite uses temporary data and isolated session buses. It exercises typing races, repeated toggles, selection and tab wraparound, privacy filters, history persistence and deletion, clipboard fixtures, reminders, file scopes, math, app ranking and non-destructive photo export. Compositor blur, focus, system tray and global shortcut integration still need checking on each supported desktop setup.
