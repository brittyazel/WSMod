# Playing on another server

`WildStar64.exe` expects its first command-line word to be `/auth` (the retail launcher starts it with no program
name). Started the normal Windows way, it opens the old launcher instead. The loader fixes this itself: it hands the
game the right arguments, so any way of starting `WildStar64.exe` works, and **the default server is
[Bezgelor](https://bezgelor.com)**.

The first time the game starts, the loader creates `Client64\wsmod\settings.ini`, the file that holds the settings of
every feature you play with, one `[section]` each (the diagnostics are in `diagnostics.ini` beside it). The Custom
Server section looks like this:

```
[custom_server]
auth = bezgelor.com
auth_nc =
patcher =
banners =
crash_reports =
website =
language = en
settings_folder = WildStar
realm_data_center_id = 9

custom_args =
```

**To join another server it is enough to change `auth`:** what is empty follows from it.

| Setting | Meaning |
|---|---|
| `auth` | the login server, host or IP with an optional `:port` (letters, digits, `. - : _` only). Default `bezgelor.com` |
| `auth_nc` | the second login server (NCSoft's), if it is another one. Empty: the same as `auth` |
| `patcher` | the patch server, if it is another one; the game only tests its connection. Empty: the same as `auth` |
| `banners` | the folder with the store's banners (`data.json`), which the login screen asks for. Empty: `http://<auth>/banners/`; `none`: the game asks for none |
| `crash_reports` | where the game sends its crash reports (see below). Empty: `http://<auth>/errors.php`; `none`: nowhere |
| `website` | the page that a few buttons in the store and at the login open in your browser. Empty: `http://<auth>/`; `none`: they open nothing |
| `language` | 2 to 8 letters: `en`, `de`, `fr`. Default `en`. If its files (`Patch\ClientDataEN.index` and `.archive`, say) are not installed, the game starts in a language whose files are, as it would otherwise end with an error; `wsmod.log` says so. This holds for a `/lang` you type too |
| `settings_folder` | the folder for your own settings, key bindings, macros, and addons, in `AppData\Roaming\NCSOFT`: letters, digits, and `_`. Default `WildStar`. Another name gives you a second set of them, empty at first: `Test` is the folder `WildStar_Test` |
| `realm_data_center_id` | the row of the game's own table of servers it starts from, 0 to 9999. Default `9`; you hardly ever need another |
| `custom_args` | for special cases: arguments for the game as you would type them, such as `/NoSound`. They count before the settings above, and what they lack is still taken from there. Empty: none |

`<auth>` is the name without the port. `banners` and `crash_reports` have to start with `http://`: the game asks them
without encryption, whatever the address says. The game came with addresses of a service that no longer exists for all
of these; while the banners' led nowhere it hung for a minute or two when it was closed. A server that does not answer
now holds it up for 10 seconds at most.

The arguments made from these are the ones the [Bezgelor Linux docs](https://bezgelor.com/community/docs/linux-client)
give: `/auth A /authNc N /lang L /patcher P /SettingsKey K /realmDataCenterId I`.

## Crash reports

When the game crashes or finds an error it sends a report, as it sent them to its makers. A report holds your Windows
user name, your computer's name, the command line (with a `/password` or `/authtoken` if you gave one there), a dump
of the game's memory, and its log, and is not encrypted. Up to WSMod 0.3.2 they went to bezgelor.com whatever server
was set. `crash_reports = none` sends none; the game still writes them to its folder `Errors`.

An error that the game goes on after, such as a creature with a look it does not have, is reported in the background:
the game used to stand still until the server had the whole report and had answered. `wsmod.log` says how it went. The
report has no dump of its memory, as writing one took even longer than the sending: the `.dmp` file in `Errors` is empty. What
the game found is in the `.txt` file, with the calls that led there. `debug_dump_errors = yes` under `[custom_server]` in
`diagnostics.ini` leaves the dump in. A crash's report always has it, and the game waits until it is sent, as it closes
right after.

## Two independent parts

1. **The `args_fixer` feature removes the program name.** `WildStar64.exe /auth host /authNc host ...` has its program
   name dropped, so the game accepts it. No `settings.ini` setting is involved. Keep it on: the game does not start
   without it.
2. **The `custom_server` feature supplies the arguments you did not give.** It needs `args_fixer`, which runs first.
   The game wants `/auth` as its first word, does not log in without `/authNc`, and ends with an error without
   `/realmDataCenterId`; so whatever you type, it gets all of them, and what you typed counts.

| Started with | The game sees |
|---|---|
| nothing (just the program) | the arguments built from `settings.ini` (Bezgelor by default) |
| `/lang fr` (no `/auth`) | the `settings.ini` arguments, with `/lang fr` in place of theirs |
| `/auth host`, anywhere in the line | `/auth host` first, `/authNc` and `/patcher` with the same host unless you gave them, and the rest from `settings.ini`; the web addresses follow that `/auth` where `settings.ini` leaves them empty |
| a line with all six arguments, `/auth` first (an old starter script) | unchanged |

Other rules: an existing file is kept as it is (an update of WSMod keeps your values, see
[settings.md](../settings.md#the-file)); unset keys keep the defaults; only the game's own calls see the rewritten line.
A `settings.ini` that exists but has a mistake in it, whether a bad value or a syntax error anywhere in the file, is
refused and nothing is supplied, so a typo never connects you to the wrong server. A window then says what is wrong
and in which line, and the game does not start (unless you gave it an `/auth` of your own: then the defaults fill in
the rest, and no crash reports are sent). A `/realmDataCenterId` that the game's table does not have is told the same
way. That holds for an older version's file with a syntax error too: it is updated once you have put it right.
