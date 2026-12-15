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

Use `:help` to browse commands and keyboard shortcuts without leaving Izumi.
Type to filter by command, alias, keyword, or example. Use Up/Down to select
an entry and Enter to copy a command into the prompt for editing. A second
Enter runs the command. Esc closes help and returns to the same trace view.

| Command | Description |
|---------|-------------|
| `:help` | Open searchable command and shortcut help |
| `:q`    | Quit        |
| `:quit` | Quit        |
| `:open (path)`    | Open a file on the current panel |
| `:o (path)`    | Open a file on the current panel |
| `:recent` | Choose one of the ten most recently opened primary traces |
| `:attach (path)` | Merge another trace's lanes into the focused open panel |
| `:at (path)` | Merge another trace's lanes into the focused open panel |
| `:savesession <path>` | Save the current debug session |
| `:opensession <path>` | Restore a saved debug session |
| `:sources` | List sources and toggle attachments in the focused panel |
| `:findpc 0x(address)` | Search and go to the first appearance of the address |
| `:findinst (instruction)` | Search and go to the first appearance of the instruction |
| `:copyinst [path]` | Copy the top instruction in the focused panel as a plain-text summary |
| `:activeat <cycle>` | List instructions with a stage active at the given cycle |
| `:nextflush` / `:prevflush` | Jump to the next or previous pipeline flush burst in the focused panel |
| `:finddivergence [panel]` | Compare PC sequences and jump to their first mismatch |
| `:compareinst [panel]` | Show the top instruction in each panel side by side |
| `:filterinst <text> [context]` | Show instructions whose disassembly contains the given text |
| `:next` | Next appearance of the last search |
| `:prev` | Previous appearance of the last search |
| `:gotocycle (cycle)` | Set the first visible cycle in the focused panel |
| `:autocycle` | Follow the earliest stage in the focused panel's visible rows again |
| `:back` | Return to the previous view in the focused panel's jump history |
| `:forward` | Go forward in the focused panel's jump history |
| `:jumpmarker (index)` | Put the indicated marker's cycle at the left edge without changing the instruction |
| `:nohighlight` | Clear search highlights in the focused panel |
| `:newpanel` | Create a new panel |
| `:maximize` | Toggle fullscreen for the focused panel, keeping the status line and restoring the split afterward |
| `:resizepanel <percent>` | Give the focused panel a share of the available rows in the split view, from 1 to 99 |
| `:resizepanel equal` | Restore equal-height panels |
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
| `:set show_stalls on\|off` | Show or hide odd-numbered lanes in the focused panel (default: `on`) |
| `:set watch_files on\|off` | Detect changes to open traces and offer to reload them (default: `off`) |
| `:set color (element) (foreground color) (background color) <bold>` | Set color of the element (not persistent) |
| `:panelsync` | Sync movement of all the panels |
| `:paneldesync` | Desync movement of all the panels |
| `:createmarker [cycle [name]]` / `:cmark [cycle [name]]` | Mark a cycle, optionally with a name. Defaults to the first visible cycle. |
| `:removemarker (index)` / `:rmmark (index)` | Remove a marker by its displayed index |
| `:movemarker (index) (cycle)` / `:mvmark (index) (cycle)` | Move a marker to another cycle |
| `:markerdelta (index) (index)` | Show the absolute cycle difference between two markers in the focused panel |
| `:alignmarkers (marker) (panel) (marker)` | Align a marker in the focused panel with a marker in another panel |
| `:unalignmarkers` | Restore absolute cycle labels for both panels in the focused pair |
| `:exportclip (marker) (marker) (path) [before] [after]` | Export a reopenable Kanata excerpt from the focused panel |

Use the zero-based indices displayed next to the markers. For example, after
`:cmark 100` and `:cmark 145` in an empty panel, `:markerdelta 0 1` shows
`Delta: 45 cycles` in the status bar.

With two traces open in two panels, mark the same event in each trace.
From the second panel, run `:alignmarkers 0 0 0` to align its first marker
with the first marker in the top panel (panel 0). Both timelines start at
`+0` and jump to instructions near their chosen event. Scrolling through
instructions keeps the cycle origins fixed. Markers list their offsets and
absolute cycle numbers. Alignment uses the selected cycles at the time of
the command; run it again after editing a marker to use its new position.
Opening another trace, closing either panel, or changing the horizontal cycle
position manually ends that pair's alignment.
Run `:exportclip 0 1 bug.kanata 5 10` to export the interval between markers
0 and 1, plus five staged instructions before and ten after in instruction
order. Omit the counts to export only instructions whose recorded lifetimes
overlap the inclusive range. Instructions already in flight are included, and
their stages keep their full durations and original cycle numbers, even
outside the range. An unfinished stage is treated as in flight from its start.
The output can be opened with `:open bug.kanata`; existing files are protected.

The clip reflects the **loaded panel**, including attached lanes. It uses
compact instruction IDs and distinct lane numbers for each source/lane
pair when attachments are present. It preserves PCs, disassembly, stage
timings and the flush status of completed instructions. It does not carry
dependency arrows, tooltips or original simulator IDs, which Izumi does not
retain. Finished instructions use their last recorded stage boundary for
retirement or flush; instructions with an unfinished lane remain open.

The old `createtimeline`, `removetimeline`, and `movetimeline` names and
their short aliases (`ctime`, `rmtime`, `mvtime`) still work.

Jump history keeps up to 100 positions per panel. Successful searches,
`:next`/`:prev`, and `:jumpmarker` record the view they leave. Scroll normally
without adding entries; a new jump after `:back` clears the forward history.
Opening a new primary trace clears that panel's history. A marker jump or
history restore keeps its cycle at the left edge until you scroll or search
to another row. Use `:ctime <cycle>` to create a marker and its displayed
zero-based index with `:jumpmarker`.

After a successful `:findpc` or `:findinst`, matching instructions are
underlined in that panel's instruction column. The last selected match has
inverted colors. Use `n`/`N` to move between matches. `:nohighlight` hides
the marks until the next successful `:findpc` or `:findinst`; `n`/`N` still
work. Opening a new primary trace clears that panel's search.

Paths passed to `:open`/`:o` and `:attach`/`:at` support `~/…` using `$HOME`
and `~username/…` using that user's home directory. Autocomplete uses the same
expansion. Unknown users and unavailable HOME directories return a file error
and no completion suggestion; usernames are never silently truncated.

`:copyinst` sends the instruction's ID, PC, disassembly, and stage timings
to the terminal clipboard using OSC 52. This requires a terminal and any
multiplexer in between to accept clipboard writes; there is no clipboard
confirmation from the terminal. Use `:copyinst summary.txt` to write the
same text to a new file without overwriting an existing one.
`:recent` lists up to ten primary traces opened on the command line or
with `:open`, most recent first. Use Up/Down (or `j`/`k`) to select, Enter
to open the selection in the focused panel, or Esc to close the list.
Paths are stored locally in `$XDG_STATE_HOME/izumi/recent`
(default: `$HOME/.local/state/izumi/recent`). If the state directory is
unavailable, Izumi still remembers traces opened during that run.
`:activeat 120500` scans the focused panel, including attached lanes. A
completed stage is active from its start up to, but excluding, its end.
A stage with no recorded end is treated as open-ended. Each matching
instruction appears once. Use Up/Down (or `j`/`k`) to select, Enter to
jump to the instruction, or Esc to close the list.
### Comparing two traces

Open two traces and position the top row of each panel at the same event.
`:finddivergence` compares the recorded PCs from those positions in instruction
order. Use `:finddivergence <panel>` to select a zero-based comparison panel
when more than two panels are open. Instruction IDs and cycle numbers can
differ between the traces, and rows without a PC are skipped. The comparison
includes recorded PCs for flushed instructions.

At the first different PC, both panels jump to the differing rows. If one
sequence runs out after a matching prefix, the shorter panel stays at its last
PC and the longer panel jumps to its first extra PC. If both sequences match
to the end, the panel positions stay unchanged.

Use `:compareinst` to inspect the two top instructions side by side. With more
than two panels, pass the zero-based index of the other panel. The view shows
the PCs, disassembly, stage lanes, and durations. Each stage start is relative
to that instruction's earliest recorded stage. Stages are shown in recorded
order; differing fields on the same row are bold. Scroll with Up/Down (or
`k`/`j`) and press Esc to return to the same trace positions.
`:filterinst vsetvli 2` keeps each case-sensitive match plus two recorded
instructions before and after it. Use a single token for the search text.
Instruction IDs and cycle numbers are unchanged. Scrolling and searches stay
within the filtered rows; Esc restores the previous unfiltered position.
Opening or attaching a trace clears the focused panel's filter.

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

With `:set watch_files on`, changes to the primary trace or an attached trace
bring up a confirmation dialog. Press `y` to reload that panel's
trace sources while keeping its markers and scroll position, or `n`/Escape
to keep the currently displayed data. A failed reload also keeps the open
trace. Add `set watch_files on` to your Izumi configuration to enable it at
startup.

Use `h`/`l` or the left/right arrows to scroll the timeline by one cycle.
`50l` scrolls by 50 cycles; `H`/`L` scroll by one screen of cycles and also
accept counts. Horizontal keys move all panels when `:panelsync` is on, using
each panel's visible width for page moves. The instruction rows stay in place,
and the chosen cycle stays fixed through vertical scrolling and resize. Use
`:autocycle` to resume automatic positioning; opening another trace also
restores it.

> [!IMPORTANT]
> Information for the `:set color` command
>
> The `<element>` option can be one of the following:
> - `text` Sets the color of the text shown on the screen
> - `commands` Sets the color of the commands shown on the bottom of the screen when typing one
> - `box` Sets the color of the box around the window
> - `status` Sets the color of the status of the application at the bar on the bottom of the screen
> - `error_text` Sets the color of the text shown on errors
> - `timeline` Sets the color of the timelines generated
> - `stage_1` Sets the color of the first stage of the pipeline
> - `stage_2` Sets the color of the second stage of the pipeline
> - `stage_3` Sets the color of the third stage of the pipeline
> - `stage_4` Sets the color of the fourth stage of the pipeline
> - `stage_5` Sets the color of the fifth stage of the pipeline
> - `stage_6` Sets the color of the sixth stage of the pipeline
> If there are more than six stages, the color of the seventh and following stages will return to the color of the first stage and repeat the cycle.
>
> It requires the color to be one of the list:
> - `black`
> - `white`
> - `red`
> - `green`
> - `yellow`
> - `blue`
> - `magenta`
> - `cyan`
>
> The `<bold>` option is optional. If you want to set a color to bold, just add `bold` at the end of the command.

### Panel sizes

With multiple panels open, `:resizepanel 70` gives the focused panel 70% of
the rows above the status bar. The other panels split the remaining rows.
Izumi keeps that ratio when you resize the terminal, leaving room for the
other panels where possible. Use `:resizepanel equal` to reset the split.

`:maximize` toggles between fullscreen and the current split. You can switch
the fullscreen panel with `:panelcmd j` or `:panelcmd k`.

### Keybindings

| Key | Description |
|-----|-------------|
| `n` | Next appearance of the last search |
| `N` | Previous appearance of the last search |
| `j` | Move down |
| `KEY_DOWN` | Move down |
| `k` | Move up |
| `KEY_UP` | Move up |
| `J` / `K` | Scroll down/up by one screen row, including within a tall instruction |
| `PageDown` / `PageUp` | Scroll down/up by a page of screen rows |
| `h` / `l` or `←` / `→` | Move left/right by one cycle; a prefix such as `50l` moves 50 cycles |
| `H` / `L` | Move left/right by a visible page of cycles |
| `Enter` | Inspect the top instruction in the focused panel |
| `↑` / `↓` in command mode | Browse earlier/later submitted commands |

Press `:` and `↑` to recall a command. You can edit it before pressing Enter.
Press `↓` past the newest entry to return to the draft you were typing. Izumi
keeps up to 100 entries for the current run.

### Saved debug sessions

Use `:createmarker 140 "stall start"` to label a cycle, then
`:savesession "debug session.izumi"` to save your panels, open traces,
attachments, positions, and markers. The session also keeps the focused panel,
panel sync, and empty-row display setting.

`:opensession "debug session.izumi"` replaces the current panels after all
referenced traces load successfully. If a file is missing or unreadable, your
current panels stay open. The session references the traces by paths relative
to the session file; it does not copy their contents. Move or share the session
and traces together, keeping their relative layout. Saving again replaces the
session file atomically.

### Instruction details

The top row of the focused panel is the current selection. Press `Enter` to
open a full-screen view with the instruction ID, PC, full disassembly and each
recorded stage's lane, start cycle and duration. Stages without an end are
shown as open. Attached stages include their source in the lane label.

Use the arrow keys, `j`/`k`, or `PageDown`/`PageUp` to scroll. Press `Esc`
to return to the same trace position.

### Multiple lanes

Kanata `S` and `E` records identify their lane with the second argument after
the instruction ID. Izumi displays all active lanes of an instruction on
separate stacked subrows, on one shared cycle axis. Lane IDs are shown next to
the subrows and sorted numerically; gaps in the lane numbers do not reserve
blank lines. Stages on odd-numbered lanes (1, 3, 5, ...) use black text
on gray regardless of their label or source. Even-numbered lanes use the
stage palette. Terminals with a basic ANSI palette use its light background slot.
Use `:set show_stalls off` to hide odd-numbered lanes from the focused
panel, including those from attachments. Their rows collapse without
changing the trace data. Use `:set show_stalls on` to restore them.

An instruction with multiple active lanes has one header showing its instruction
ID, PC and label, followed by `Lane 0`, `Lane 1`, etc. Only lanes with a positive
duration or an unfinished stage are shown. Single-lane instructions retain the
existing two-line layout. `:set stage_width <n>` controls stage-name truncation
as before. Instruction IDs are not renumbered, and `:toggleemptyrows` still
controls entire empty instruction rows independently.

`j`/`k` navigate by instruction, while `J`/`K` and PageDown/PageUp let you
reach lower lanes of an instruction taller than the panel. Numeric prefixes
work with `J`/`K`. Searching or opening a trace resets the within-instruction
scroll offset. Resizing and timelines clip lane content to the available panel
area.

### Finding pipeline flushes

Flushed instructions have a `!` in the left margin, even when they have no
recorded stages. `:nextflush` and `:prevflush` jump to the first flushed
instruction in a burst. A burst is a run of flushed instructions in recorded
instruction order: missing IDs do not split it, but a recorded non-flushed
instruction does. From inside a burst, `:prevflush` first returns to its start.

### Attaching other traces

Pass a gzip-compressed trace directly to `izumi run.kanata.gz`, `:open`, or
`:attach`. Izumi detects gzip from the file contents and decompresses it as
it reads. A corrupt trace fails to open or attach without replacing an
already open trace.

`:attach <path>` parses another Kanata trace and merges its lanes into the
focused panel, matching instructions by ID. This is how CVFPU traces can be
viewed alongside the core trace from the same run: open the core trace, then
attach each CVFPU log. Stage cycles keep their original values, so both traces
share the same horizontal axis.

Each attached file becomes a new source. Lanes from the primary file are
labelled `Lane N`; lanes from attached files are labelled with the file's
basename and lane, e.g. `fpuv_top.kanata.log:1`. Identical lane IDs from
different files therefore remain distinct lanes. Repeating `:attach` merges
additional files. Instructions that exist only in an attached trace are added
with that trace's labels; the primary trace's PC, disassembly and labels are
never overwritten. Opening a new primary trace with `:open` clears all attached
sources. There is no detach command yet.

Use `:sources` to declutter a panel. Select an attachment with ↑/↓, press
Space to hide or show its lanes, and press Esc to return to the same instruction.
The primary trace stays visible. Hiding an attachment keeps its instructions
and data available to searches; it collapses its lane rows and lets the cycle
axis follow the visible stages. Each panel keeps its own visibility settings
until you open a different primary trace or close the panel.

## Screenshot

![Screenshot](.github/screenshot.png)

I know it's not the best looking tool, but it's a start (now it has colors :D).

---

![Izumi Konata](https://external-content.duckduckgo.com/iu/?u=https%3A%2F%2Fstatic.zerochan.net%2FIzumi.Konata.full.955876.jpg&f=1&nofb=1&ipt=11ebd39eb2229bec63db528410089c03d01dd9a541df01063ee5c809b6c69f58&ipo=images)
