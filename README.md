# izumi_tui (aka Izumi)

Izumi is a multi-format instruction pipeline dump TUI visualizer based on [shioyadan/Konata](https://github.com/shioyadan/Konata). Izumi is the reference frontend for [Izumi-visualizer/libizumi](https://github.com/Izumi-visualizer/libizumi), which provides the required parsing capabilities.

> [!Note]
> The tool is still under development and may not work properly with full
> features of the format.

## Supported features

- Instruction

    Only support for file identificator
- Stage
- Multiple Kanata lanes in a single trace, displayed as stacked subrows
- Line on left
- End of stage (for multiple cycle stages/stalling the pipeline)
- End of instruction

## Requirements

- `ncurses`
- `libizumi` (can be built alongside `izumi_tui`)
- `make` (build only)
- `autotools` (build from source only, not needed in distribution packages)
- `gettext` tools (`msgfmt`, build only, optional: without them translations are not installed)

## Building (and installing)

If you cloned the repository instead of downloading a distribution package,
start by generating the build system:

```sh
autoreconf --install
```

With the `configure` script available, you can follow the traditional mantra:

```sh
mkdir build && cd build       # Any path supported!
../configure
make
(sudo) make install
```

Some intersting `configure` flags:
- `--without-system-libizumi` to build libizumi alongside izumi_tui (libizumi sources must be placed or linked in a `libizumi` directory next to the `configure` script)
- `--disable-nls` to build without translations
- `--enable-sanitizers` to enable ASAN (not recommended if you aren't actively developing Izumi!)
- `--help` to see more options!

### Nix derivation

You can also use `nix` (flakes recommended):
```bash
nix run github:Izumi-visualizer/izumi_tui
```

## Running tests

After configuring a build directory, run `make check`. The suite includes:

- C tests for command parsing/dispatch, numeric arguments, configuration files,
  autocomplete, file loading and multi-source trace attachment.
- Headless ncurses tests that inspect actual window cells, exercise panel
  lifecycle, searching, keyboard input, lane rendering, panel titles and
  terminal resizing.
- Deterministic property tests: 10,000 numeric round trips, 10,000 randomized
  tokenization/completion cases, and 3,000 timeline operations checked against
  an independent sorted-array model.
- Python PTY tests for help/version, startup, config-created panels, resize,
  search and quit. These require Python 3 and Unix PTY support. If Python 3 is
  unavailable, only the PTY test is skipped; C tests still run.
- Path tests for `~`, `~/…`, `~username` and `~username/…`, including completion,
  opening/attaching, unknown users, missing HOME and overlong usernames.
- Translation tests that check the Spanish and Catalan catalogs and the
  translated status bar and panel labels. They need `msgfmt` and the
  `es_ES.UTF-8` and `ca_ES.UTF-8` locales, and are skipped otherwise.
- Controlled allocation-failure tests for configuration cleanup and path
  expansion. These use GNU-compatible linker wrapping to fail application
  allocations without affecting libc, ncurses or sanitizer allocations.

Tests use temporary files and virtual terminals; no interactive session or
personal configuration is needed. Results are in `tests/test-suite.log` under
the build directory. CI runs normal and sanitizer builds, including the same
bounded property tests; there is no long-running fuzz campaign in CI.

For sanitizer checks, configure a separate build directory:

```sh
mkdir build-sanitized
cd build-sanitized
../configure --enable-sanitizers
make -j2 check
```

For a nonstandard libizumi installation, pass
`LIBIZUMI_CPPFLAGS='-I/path/to/include'` and
`LIBIZUMI_LDFLAGS='-L/path/to/lib -Wl,-rpath,/path/to/lib'` to `configure`.
The tests work with the pinned libizumi dependency used by the Nix build.

To measure coverage with GCC and its matching `gcov`:

```sh
mkdir build-coverage
cd build-coverage
../configure --disable-shared \
  CFLAGS='-O0 -g --coverage -fprofile-abs-path' LDFLAGS=--coverage
make check
gcov -f -b src/libizumi_tui_la-*.gcno src/izumi-main.gcno
python3 ../tests/check_coverage.py .
```

`make distcheck` also verifies the distributed sources, out-of-tree builds,
tests and installation/uninstallation.

Local GCC coverage verification exercises all 79 implemented functions and
all 1,230 executable source lines (100%). The normal CI job checks this target
with `tests/check_coverage.py`; a newly uncovered line or function fails it.
The coverage checker requires Python 3 and a GCC/gcov version supporting JSON
output. Line coverage does not imply 100% branch coverage or every possible
input being tested. The suite removes no coverage lines through exclusions;
redundant numeric validation and unreachable autocomplete fallback code were
removed instead.

## Usage

Use the installed `izumi` binary...
```sh
izumi path/to/file
```
... or use the `make` wrapper:
```sh
make run ARGS=path/to/file
```

> [!IMPORTANT]
> If sanitizers are enabled, an `AddressSanitizer:DEADLYSIGNAL` error can be raised randomly when starting the program. Just kill the program and try again. If it persists, please report it.

### Languages

Izumi is available in English, Spanish and Catalan. The language follows the
usual locale environment variables (`LANGUAGE`, `LC_ALL`, `LC_MESSAGES`,
`LANG`), for example:

```sh
LANG=ca_ES.UTF-8 izumi trace.log
```

Commands and their arguments (`:open`, `:set show_empty_rows on`, ...) are the
same in every language.

Translations live in `po/`. After changing translatable strings, refresh the
catalogs with `make -C po update-po` (needs `xgettext` and `msgmerge`).

### Commands

| Command | Description |
|---------|-------------|
| `:q`    | Quit        |
| `:quit` | Quit        |
| `:open (path)`    | Open a file on the current panel |
| `:o (path)`    | Open a file on the current panel |
| `:attach (path)` | Merge another trace's lanes into the focused open panel |
| `:at (path)` | Merge another trace's lanes into the focused open panel |
| `:savesession <path>` | Save the current debug session |
| `:opensession <path>` | Restore a saved debug session |
| `:findpc 0x(address)` | Search and go to the first appearance of the address |
| `:findinst (instruction)` | Search and go to the first appearance of the instruction |
| `:next` | Next appearance of the last search |
| `:prev` | Previous appearance of the last search |
| `:gotocycle (cycle)` | Set the first visible cycle in the focused panel |
| `:autocycle` | Follow the earliest stage in the focused panel's visible rows again |
| `:newpanel` | Create a new panel |
| `:panelcmd j` | Select next panel |
| `:panelcmd k` | Select previous panel |
| `:closepanel` | Close focused panel |
| `:c` | Close focused panel |
| `:closepanel (index)` | Close requested panel |
| `:c (index)` | Close requested panel |
| `:closeallpanels` | Close all panels |
| `:ca` | Close all panels |
| `:set bar_offset (amount)` | Set offset of the vertical bar (not persistent) |
| `:set stage_width (amount)` | Set width of the stage on the pipeline visualizer (not persistent) |
| `:toggleemptyrows` | Toggle empty instruction rows across all panels |
| `:set show_empty_rows on\|off` | Show empty instruction rows or hide them (default: `on`) |
| `:set watch_files on\|off` | Detect changes to open traces and offer to reload them (default: `off`) |
| `:set color (element) (foreground color) (background color) <bold>` | Set color of the element (not persistent) |
| `:panelsync` | Sync movement of all the panels |
| `:paneldesync` | Desync movement of all the panels |
| `:createmarker [cycle [name]]` / `:cmark [cycle [name]]` | Mark a cycle, optionally with a name. Defaults to the first visible cycle. |
| `:removemarker (index)` / `:rmmark (index)` | Remove a marker by its displayed index |
| `:movemarker (index) (cycle)` / `:mvmark (index) (cycle)` | Move a marker to another cycle |
| `:markerdelta (index) (index)` | Show the absolute cycle difference between two markers in the focused panel |

Use the zero-based indices displayed next to the markers. For example, after
`:cmark 100` and `:cmark 145` in an empty panel, `:markerdelta 0 1` shows
`Delta: 45 cycles` in the status bar.

The old `createtimeline`, `removetimeline`, and `movetimeline` names and
their short aliases (`ctime`, `rmtime`, `mvtime`) still work.

Paths passed to `:open`/`:o` and `:attach`/`:at` support `~/…` using `$HOME`
and `~username/…` using that user's home directory. Autocomplete uses the same
expansion. Unknown users and unavailable HOME directories return a file error
and no completion suggestion; usernames are never silently truncated.

> [!NOTE]
> The `:set` commands are not persistent, so you will need to set them again on the next run.

Empty rows include instruction-ID slots with no instruction and instructions
with no recorded pipeline stages. Showing them preserves the original ID-space
spacing; hiding them packs the remaining rows together. Instruction IDs and
trace data are never renumbered or modified. When empty rows are hidden, `j`/`k`
and their numeric prefixes move through visible instructions. The status bar
shows the current setting. You can also put `set show_empty_rows on` or
`set show_empty_rows off` in your Izumi configuration file.

This toggle cannot create rows for instructions absent from the trace's ID
space: a file containing only sequential IDs for accepted FPU operations has
no gaps to reveal.


Use `h`/`l` or the left/right arrows to scroll the timeline by one cycle.
`50l` scrolls by 50 cycles; `H`/`L` scroll by one screen of cycles and also
accept counts. Horizontal keys move all panels when `:panelsync` is on, using
each panel's visible width for page moves. The instruction rows stay in place,
and the chosen cycle stays fixed through vertical scrolling and resize. Use
`:autocycle` to resume automatic positioning; opening another trace also
restores it.
