# Isle Notch

A dynamic island for the Cutefish desktop, after the Isle Notch design.

It is its own program, not a part of the compositor. It draws a band along the
top edge of the screen, the height of the menu bar, and opens into a card on a
tap. Everything about it — the settings, the update check, the icon in the
launcher — lives here, so the notch can be rebuilt, replaced or removed without
touching the shell.

This is a from-scratch implementation in C++ on the Qt-free Cutefish toolkit.
No code from any other notch project is in it.

## Building

Needs CMake 3.22 or newer, Ninja, a C++20 compiler, GoogleTest,
`dbus-run-session` for the tests, and an **installed CutefishToolkit 1.0** — the
same toolkit the desktop's own applications link, found with
`find_package(CutefishToolkit 1.0 REQUIRED)`.

```sh
cmake -S . -B build -G Ninja
ninja -C build
ctest --test-dir build
```

Three things come out of it:

| Target | What it is |
| --- | --- |
| `isle-notch` | the island |
| `isle-notch-capture` | draws the card to a PNG with no session, for reviewing the ink |
| `isle-core-tests` | the unit tests, run inside a private bus |

## Installing

Nothing here installs anything on its own. Two scripts do, and both are meant to
be read first:

```sh
packaging/build-deb.sh                      # → dist/cutefish-isle-notch_<version>_<arch>.deb
packaging/install.sh --check                # say what would change, write nothing
sudo packaging/install.sh                   # place staged-rootfs
sudo packaging/install.sh --revert          # remove exactly what was placed
```

`install.sh` keeps a manifest at `/var/lib/cutefish/isle-notch.manifest`, so it
only ever overwrites what it placed unless told with `--force`, and `--purge`
takes the user's settings file with it. `ISLE_NOTCH_PREFIX=/tmp/root` runs the
whole thing against another root.

What ships, and why each piece is there:

```
usr/bin/isle-notch                                   the island
etc/xdg/autostart/isle-notch.desktop                 starts with the session
usr/lib/systemd/user/cutefish-isle-notch.service     the same, for whoever prefers it (shipped disabled)
usr/share/applications/isle-notch.desktop            the launcher entry, which opens the settings
usr/share/icons/hicolor/scalable/apps/isle-notch.svg its icon
usr/share/cutefish/isle-notch/defaults.conf          the packaged defaults a vendor may retune
usr/share/cutefish/compositor/window-placement-clients.d/isle-notch
                                                     see "Placement" below
```

## Running

```
isle-notch                 draw the island and serve the settings
isle-notch --settings      open the settings page; asks the island already up to show it
isle-notch --no-window     serve the settings with no island at all
isle-notch --output NAME   hang the island from one named output
isle-notch --version       say which island this is and leave
```

One notch at a time. A second one finds `org.cutefish.Notch1` taken and leaves
quietly, and `--settings` hands its request to the one that is up rather than
drawing a competing island.

## Settings

`~/.config/cutefish/isle-notch.conf`, `[Island]` section. The card's own gear
writes it, and so does anything over the bus; the notch follows the file while it
runs, so a change shows without a restart. Packaged defaults in
`/usr/share/cutefish/isle-notch/defaults.conf` are read first and the user's
file over them. The packaged file opens at `expandedWidth=820`, so an installed
island is wider than the built-in 720 until you change it yourself.

| Key | Values | Built-in | What it is |
| --- | --- | --- | --- |
| `enabled` | true/false | `true` | whether the island is there |
| `shape` | `compact` `auto` `wide` | `auto` | how wide the closed band is |
| `expandedWidth` | 360–1600 | 720 | how wide the card opens |
| `cornerRadius` | 8–28 | 22 | the round of the housing |
| `media` | true/false | `true` | the now-playing page |
| `timers` | true/false | `true` | the countdown page |
| `assistant` | true/false | `true` | the assistant page |
| `bot` | true/false | `true` | the connected helper page |
| `peek` | true/false | `true` | whether a hover opens the card |
| `indicator` | true/false | `true` | the dot that says something is live |
| `shelf` | true/false | `true` | whether finished activity is kept |
| `shelfDays` | 1–30 | 7 | for how long |
| `updateRepo` | `owner/name` | empty | where releases are published |

A value that is not its setting's kind, or outside its bounds, is left in the
file and reads as the default — a hand edit cannot draw the island wrong, and it
is not silently thrown away either.

There is no height setting. The closed band is the menu bar's height, which the
island draws to rather than decides. There is no glass setting either: the
housing is the screen's own black, drawn opaque, so there is nothing behind it to
thin and no amount of it to ask for.

## Over the bus

Service `org.cutefish.Notch1`, object `/org/cutefish/Notch1`, interface the same
as the service. Each setting is a property of its own name with a `set<Name>`
method, and a value that does not fit answers
`org.cutefish.Notch1.Rejected` with the reason, which is what lets a settings
page roll its control back. When a value moves, `<name>Changed` carries the new
one.

Read-only: `version` (this build) and `height` (the menu bar's).
Actions: `openSettings` and `checkUpdates`, both answering whether there was
something to do.

## Updates

The card's settings page shows this build's version and one pill that says what
can be done about it. That is the whole feature: **the island finds an update, it
never installs one.** It does not replace a running binary, restart itself, or
run anything it downloaded — the way to take an update is to build or fetch the
release yourself.

It asks `https://api.github.com/repos/<owner>/<name>/releases/latest` through the
system's `curl`, as a subprocess, so nothing is linked in for it. That is the
only network the island uses, and it happens when you press the pill. Nothing is
asked until you name a repository:

```sh
isle-notch --settings      # then set the repository on the page, or:
gdbus call --session --dest org.cutefish.Notch1 --object-path /org/cutefish/Notch1 \
       --method org.cutefish.Notch1.setUpdateRepo yourname/isle-notch
```

Until then the pill says where to set it rather than guessing at a repository you
did not mean. Versions are compared a number at a time, so `0.10.0` is newer than
`0.9.0`, a leading `v` means nothing, and a release is newer than the look-ahead
that came before it.

The usual way to name the repository is at build time, since whoever builds the
island is the one who knows where it is published:

```sh
ISLE_NOTCH_REPO=yourname/isle-notch packaging/build-deb.sh
```

That fills `updateRepo` into the packaged defaults, so every install of that
package checks your repository with nothing set by hand. A person's own file still
wins over it.

## Placement

The island sits over the panels, along a screen's top edge — placement the window
manager would otherwise decide. The compositor allows that by **canonical
executable path**, from a directory that any package may add a file to, one path
per line:

```
/usr/share/cutefish/compositor/window-placement-clients.d/
```

This package puts its own path there, so the notch is granted by the notch and a
different island can take its place without the compositor being rebuilt. The
compositor keeps no name of its own in the list; only the system's directory is
read, because an allowlist any program could write to would be no allowlist.

Without the grant the island still runs and serves its settings, and says where
the placement came out rather than drawing in the wrong layer.

## Layout

```
src/core/      springs, the card's shape and room, the settings file, the bus
               service, the media watcher, the update check
src/island/    the window, the card's drawing, the glyphs it paints
tools/         the capture harness
tests/         the core unit tests, and the private bus they run on
packaging/     the .deb recipe and the installer
staged-rootfs/ exactly what ships
```

Nothing in `src/` reaches into the compositor's sources. The one thing it asks of
the shell is the placement grant above.
