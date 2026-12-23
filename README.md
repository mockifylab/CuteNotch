<div align="center">

# CuteNotch

**A dynamic island for the Cutefish desktop.**

![v2.1.0](https://img.shields.io/badge/version-2.1.0-2f6fed?style=flat-square)
![Cutefish OS](https://img.shields.io/badge/Cutefish%20OS-1.0-30d158?style=flat-square)
![C++20 · Skia](https://img.shields.io/badge/C%2B%2B20-Skia-0a84ff?style=flat-square)
![BSD-3-Clause](https://img.shields.io/badge/license-BSD--3--Clause-8e8e93?style=flat-square)

![The island at rest, wearing its companion](docs/screenshots/notch-resting.png)

</div>

The island is `isle-notch`, its settings are `isle-notch-settings`, and the name the
desktop shows for both is CuteNotch.

It is its own program, not a part of the compositor. It draws a band along the top
edge of the screen, the height of the menu bar, and opens into a card on a tap.
Everything about it — the settings, the update check, the icon in the launcher —
lives here, so the notch can be rebuilt, replaced or removed without touching the
shell.

This is a from-scratch implementation in C++20 on the Qt-free Cutefish toolkit: Skia
for the ink, the session's own bus for what the band says. No code from any other
notch project is in it.

## The band and its companion

The closed band is the menu bar's own height and carries the clock. While nothing is
up it wears two white eyes that blink, glance about, go happy under the pointer and
fall asleep with a floating `z` after five quiet minutes — and a sleeping pair still stirs every
quarter-minute, because a companion that never moves is a drawing. They yield inside 150 ms of
anything else arriving, because a companion is not an interruption.

| A companion that wakes | What it says when you unlock |
| --- | --- |
| ![The pair at rest](docs/screenshots/notch-resting.png) | ![The welcome banner](docs/screenshots/notch-welcome.png) |

The welcome is driven by `logind` — an `Unlock` or a `SessionNew` opens the band out
from both edges at once, says hello, and collapses back the way it came.

## Eight pages in the card

A tap opens the card under a concaved navigation bar: the pages at the left with a
pill that slides to whichever one you are on, the clock and the gear at the right.

| Music | Focus | Notifications | Shelf |
| --- | --- | --- | --- |
| ![Music](docs/screenshots/panel-music.png) | ![Focus](docs/screenshots/panel-focus.png) | ![Notifications](docs/screenshots/panel-notifications.png) | ![Shelf](docs/screenshots/panel-shelf.png) |
| The record the player has up, its transport, and its words when it has them. | A ring, the lengths, and a start that counts down on the band. | What arrived, kept until you read it. | What the island was shown, with the clipboard's history beside it. |

| Files | Calendar | Controls | System |
| --- | --- | --- | --- |
| ![Files](docs/screenshots/panel-shelf-files.png) | ![Calendar](docs/screenshots/panel-calendar.png) | ![Controls](docs/screenshots/panel-controls.png) | ![System](docs/screenshots/panel-system.png) |
| The shelf's other half: what was copied that was a file, with its own thumbnail. | The day, the week, and what is on it when something says there is. | Brightness and volume, and the toggles a session can reach without root. | Load, held memory and the rates on the wire, read from the machine itself. |

The eighth page is the island's own summary — what it is, which build, what is currently live on
it, and the disk reading the System cards have no room for:

![Overview](docs/screenshots/panel-overview.png)

## The settings application

No sidebar: one bar across the top carries the window's buttons, the island's mark,
its name and build, the switcher between the four groups and whether an island is
answering. Under it a banner says what the group is for, beside a picture of the
notch drawn from the same state the switches are.

| The island's own group | The modules it holds |
| --- | --- |
| ![Settings, light](docs/screenshots/settings-island-light.png) | ![Settings, modules](docs/screenshots/settings-modules-dark.png) |

| Where it looks for a release | What this build is |
| --- | --- |
| ![Settings, updates](docs/screenshots/settings-updates-dark.png) | ![Settings, about](docs/screenshots/settings-about-dark.png) |

Two things the page will not do: it cannot resize the notch, and it does not hold a
value of its own. The band's height belongs to the menu bar, so that row only reads
it out, and every control is redrawn from what the island says back — which is what
lets a write the notch refuses roll its own switch back.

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

Five things come out of it:

| Target | What it is |
| --- | --- |
| `isle-notch` | the island |
| `isle-notch-settings` | its settings application |
| `isle-notch-capture` | draws the band and every page to PNGs with no session, for reviewing the ink |
| `isle-notch-settings-capture` | draws each settings group, light and dark |
| `isle-core-tests` | the unit tests, run inside a private bus |

## Installing

Nothing here installs anything on its own. Two scripts do, and both are meant to be
read first:

```sh
packaging/build-deb.sh                      # → dist/cutefish-isle-notch_<version>_<arch>.deb
packaging/install.sh --check                # say what would change, write nothing
sudo packaging/install.sh                   # place staged-rootfs
sudo packaging/install.sh --revert          # remove exactly what was placed
```

`install.sh` keeps a manifest at `/var/lib/cutefish/isle-notch.manifest`, so it only
ever overwrites what it placed unless told with `--force`, and `--purge` takes the
user's settings file with it. `ISLE_NOTCH_PREFIX=/tmp/root` runs the whole thing
against another root.

Or take the published `.deb` from this repository's releases and:

```sh
sudo dpkg -i cutefish-isle-notch_2.1.0_amd64.deb
```

What ships, and why each piece is there:

```
usr/bin/isle-notch                                   the island
usr/bin/isle-notch-settings                          its settings application
etc/xdg/autostart/isle-notch.desktop                 starts with the session
usr/lib/systemd/user/cutefish-isle-notch.service     the same, for whoever prefers it (shipped disabled)
usr/share/applications/isle-notch.desktop            the launcher entry, named CuteNotch
usr/share/icons/hicolor/scalable/apps/isle-notch.svg its icon
usr/share/cutefish/isle-notch/defaults.conf          the packaged defaults a vendor may retune
usr/share/cutefish/compositor/window-placement-clients.d/isle-notch
                                                     see "Placement" below
```

## Running

```
isle-notch                 draw the island and serve the settings
isle-notch --settings      open the settings application and leave
isle-notch --no-window     serve the settings with no island at all
isle-notch --output NAME   hang the island from one named output
isle-notch --version       say which island this is and leave

isle-notch-settings        the settings window, with or without an island running
```

One notch at a time. A second one finds `org.cutefish.Notch1` taken and leaves
quietly. The settings application is not the island: it speaks to the notch over the
bus when one is up and to the island's file when none is, so it opens either way.

## Settings

`~/.config/cutefish/isle-notch.conf`, `[Island]` section. The settings application
writes it — the card's own gear opens that application rather than drawing switches
inside the band — and so does anything over the bus; the notch follows the file while
it runs, so a change shows without a restart. Packaged defaults in
`/usr/share/cutefish/isle-notch/defaults.conf` are read first and the user's file
over them. The packaged file opens at `expandedWidth=820`, so an installed island is
wider than the built-in 720 until you change it yourself.

| Key | Values | Built-in | What it is |
| --- | --- | --- | --- |
| `enabled` | true/false | `true` | whether the island is there |
| `shape` | `compact` `auto` `wide` | `auto` | how wide the closed band is |
| `expandedWidth` | 360–1600 | 720 | how wide the card opens |
| `cornerRadius` | 8–28 | 22 | the round of the housing |
| `concave` | true/false | `true` | the ears where the housing meets the screen's edge |
| `eyes` | true/false | `true` | the companion the band wears while nothing is up |
| `media` | true/false | `true` | the now-playing page |
| `timers` | true/false | `true` | the countdown page |
| `assistant` | true/false | `true` | the assistant page |
| `bot` | true/false | `true` | the connected helper page |
| `peek` | true/false | `true` | whether a hover opens the card |
| `indicator` | true/false | `true` | the dot that says something is live |
| `shelf` | true/false | `true` | whether finished activity is kept |
| `shelfDays` | 1–30 | 7 | for how long |
| `updateRepo` | `owner/name` | empty | where releases are published |

A value that is not its setting's kind, or outside its bounds, is left in the file and
reads as the default — a hand edit cannot draw the island wrong, and it is not
silently thrown away either.

There is no height setting. The closed band is the menu bar's height, which the
island draws to rather than decides. There is no glass setting either: the housing is
the screen's own black, drawn opaque, so there is nothing behind it to thin and no
amount of it to ask for.

## Over the bus

Service `org.cutefish.Notch1`, object `/org/cutefish/Notch1`, interface the same as
the service. Each setting is a property of its own name with a `set<Name>` method, and
a value that does not fit answers `org.cutefish.Notch1.Rejected` with the reason,
which is what lets a settings page roll its control back. When a value moves,
`<name>Changed` carries the new one.

Read-only: `version` (this build) and `height` (the menu bar's).
Actions: `openSettings`, which starts the settings application, and `checkUpdates`,
both answering whether there was something to do.

The island also watches two things it does not serve: MPR2 for what is playing, and
`org.freedesktop.login1` for the unlock and session-new signals the welcome answers.

## Updates

The settings application says this build's version on its About page and what it
found under its own button, and it carries an update through from there: **the
island finds a newer release, brings its package down, and puts it in.** One button
does the next stage each time you press it — ask, take, install — and it is called
for whichever of the three it is about to do. Nothing runs on a timer and nothing
runs you never asked for.

It asks `https://api.github.com/repos/<owner>/<name>/releases/latest` through the
system's `curl`, as a subprocess, so nothing is linked in for it. From that answer
it takes the release's own `.deb`, preferring the one built for this machine, and
fetches it with `curl` into `~/.cache/cutefish/isle-notch/`, which is the only file
the update writes outside that package's own reach. A package already there is put
where it was put rather than fetched twice.

Installing runs `pkexec /usr/bin/dpkg --install` on that file. `dpkg` rather than
`apt`, so an update moves the island and nothing else — it will not quietly upgrade
the desktop around it while you are asking about a notch. `pkexec` asks you for your
password the way the session asks for anything that needs root. If you refuse, or
the package does not fit, the page says so and nothing changes.

Once it is in, the page restarts the island: the band on your screen is still the
build the update replaced, and a newer version nobody can see is not an update. It
stops the old `isle-notch`, starts the installed one, and restarts its own window so
the page you are looking at matches the island you now have.

Nothing runs on a timer: every one of those steps follows a press, and the release
the island found is said back before any of it happens. Nothing is asked until you
name a repository:

```sh
isle-notch-settings        # then name the repository on its Updates page, or:
gdbus call --session --dest org.cutefish.Notch1 --object-path /org/cutefish/Notch1 \
       --method org.cutefish.Notch1.setUpdateRepo yourname/CuteNotch
```

Until then the page says so rather than guessing at a repository you did not mean.
Versions are compared a number at a time, so `0.10.0` is newer than `0.9.0`, a leading
`v` means nothing, and a release is newer than the look-ahead that came before it.

The usual way to name the repository is at build time, since whoever builds the island
is the one who knows where it is published:

```sh
ISLE_NOTCH_REPO=yourname/CuteNotch packaging/build-deb.sh
```

That fills `updateRepo` into the packaged defaults, so every install of that package
checks your repository with nothing set by hand. A person's own file still wins over
it.

## Placement

The island sits over the panels, along a screen's top edge — placement the window
manager would otherwise decide. The compositor allows that by **canonical executable
path**, from a directory that any package may add a file to, one path per line:

```
/usr/share/cutefish/compositor/window-placement-clients.d/
```

This package puts its own path there, so the notch is granted by the notch and a
different island can take its place without the compositor being rebuilt. The
compositor keeps no name of its own in the list; only the system's directory is read,
because an allowlist any program could write to would be no allowlist.

Without the grant the island still runs and serves its settings, and says where the
placement came out rather than drawing in the wrong layer.

## Layout

```
src/core/      springs, the card's shape and room, the settings file, the bus
               service, the media, clipboard, notification and session watchers,
               the update check
src/island/    the window, the card's drawing, the pages, the companion, the glyphs
src/settings/  the settings application's own page, colours and bus bridge
tools/         the capture harnesses
tests/         the core unit tests, and the private bus they run on
packaging/     the .deb recipe and the installer
staged-rootfs/ exactly what ships
docs/          the screenshots above
```

Nothing in `src/` reaches into the compositor's sources. The one thing it asks of the
shell is the placement grant above.

## Removing it

```sh
sudo packaging/install.sh --revert
```

takes back exactly what was placed, and the compositor's own menu bar is what is left
along the top edge.
