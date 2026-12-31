---
name: treesheets-agent
description: >-
  Talk directly to a running TreeSheets instance over its local agent socket —
  run Lobster script (inline or from a file) against whatever document is
  currently open and get results or errors back. Works against any TreeSheets
  binary (dev build or installed distribution) on macOS, Linux or Windows
  (including a Windows build under Wine), source tree optional. Use
  when the user wants to inspect, automate, or script the currently open
  TreeSheets document, or asks to test/exercise the TreeSheets agent socket.
---

TreeSheets can run Lobster script against whatever document is open in a
running instance and hand a result back, over a local, token-authenticated
socket. It only exists when TreeSheets was launched with `-a` (agent mode) —
**and only in a binary built after this feature landed**; if `-a` produces
no endpoint, that TreeSheets predates it (see "No socket appears" below).

The transport depends on the platform; the protocol on top is the same:

| Platform | Endpoint | Token |
|---|---|---|
| macOS / Linux | Unix domain socket `/tmp/TreeSheets-agent-<user>-<pid>.sock` | `<endpoint>.token` |
| Windows | TCP on `127.0.0.1`, port written to `%TEMP%\TreeSheets-agent-<user>-<pid>.port` | `<endpoint>.token` |
| Windows build under Wine | same `.port` file, inside the Wine prefix (`<prefix>/drive_c/users/<user>/AppData/Local/Temp/`) | `<endpoint>.token` |

`<pid>` is the TreeSheets process ID, so each instance started with `-i` gets
its own endpoint (under Wine it's the Windows PID, not the host one). Builds
from before that change use the same names without `-<pid>`; the client finds
those too. The Windows port is picked by the OS on every launch, so always
read it from the `.port` file. Only a Windows binary built after TCP support was added
writes one.

Nothing in this skill requires the TreeSheets source tree — the socket, the
protocol, and `scripts/ts_agent.py` all work against a bare installed binary.
Source references below (file paths under `src/`) are call-outs for when you
happen to have the source checked out, not a requirement; skip them freely.

The harness reports the absolute path to this `SKILL.md`. Resolve
`scripts/ts_agent.py` relative to its parent directory — that's this skill's
own directory, independent of wherever the TreeSheets binary you're talking
to lives.

## Prerequisites

TreeSheets must already be running, started with `-a` (or with
**Script → Agent Socket** checked in its menu, which it remembers for
the next start). Check first rather
than assuming: the endpoint and token files from the table above exist only
while such an instance is up (substitute your actual username).

If nothing is running with `-a`, launch (or relaunch) one — add `-i` too if
you want a fresh instance for testing instead of forwarding to one that's
already running:

- **If you have a TreeSheets source checkout and dev build** (e.g. this
  repo): `./_build/TreeSheets.app/Contents/MacOS/TreeSheets -a` on macOS, or
  `./_build/TreeSheets -a` on Linux. A bare build directory is enough: images
  and Lobster's modules are compiled in.
- **If you only have an installed/binary distribution**, find it first — do
  not guess a path:
  - macOS: `mdfind "kMDItemCFBundleIdentifier == 'com.strlen.TreeSheets'"` or
    `mdfind -name TreeSheets.app`, or just ask the person where it's
    installed. Then `open -a "<path to TreeSheets.app>" --args -a` (or run
    the binary inside `Contents/MacOS/` directly, same as the dev-build
    case, if you need to see its stdout/stderr).
  - Linux: `command -v treesheets` / `command -v TreeSheets`, or check
    whatever package manager installed it (`dpkg -L`/`rpm -ql` for the
    TreeSheets package), or ask.
  - Windows: `where TreeSheets` in a shell, the Start-menu shortcut's target,
    or the usual `C:\Program Files\TreeSheets\TreeSheets.exe`, or ask. Launch
    it as `TreeSheets.exe -a`.
  - If you can't find an installed copy at all, say so and ask rather than
    silently giving up or fabricating a path.

### Windows build under Wine (Linux host)

A Windows `TreeSheets.exe` (e.g. from the MinGW cross-build in
`_build_win32/`) works under Wine, and the Linux-side client can reach it:
Wine maps the Windows TCP socket onto a real host socket on `127.0.0.1`.

- Images and Lobster's standard modules are compiled into the exe, so it runs
  straight from the `cmake --build` directory.
- Launch it from that folder: `wine TreeSheets.exe -a -i`
  (add `WINEDEBUG=-all` to silence Wine's console noise).
- For testing, use a throwaway prefix instead of relying on `-i`, just like
  the throwaway `$HOME` advice below: `WINEPREFIX=/tmp/ts_wine wineboot -i`
  once (about 10 seconds), then `WINEPREFIX=/tmp/ts_wine wine TreeSheets.exe -a -i`.
  On Windows, TreeSheets keeps its settings (and the list of files to restore
  on startup) in the registry, which lives inside the prefix.
- **Older TreeSheets builds show an error box at startup in a new prefix**:
  *"Can't open registry key 'HKCU\Control Panel\International\User
  Profile' (error 2: File not found.)"*. It's harmless: a wxWidgets 3.3 bug
  logs an error when this key is missing, but the UI language is still
  detected correctly (fix proposed in wxWidgets/wxWidgets#27067). Current
  TreeSheets filters that message out (`SetupInternationalization()` in
  `src/tsapp.h`). For an older binary, the box stays open until someone
  clicks OK, which gets in the way of unattended runs, so create the key
  once per prefix before launching:
  `WINEPREFIX=/tmp/ts_wine wine reg add 'HKCU\Control Panel\International\User Profile' /f`.
- The client finds the `.port` file in `$WINEPREFIX` (or `~/.wine`) on its
  own when no native Linux socket exists, so export the same `WINEPREFIX` for
  it. Otherwise pass `--endpoint <prefix>/drive_c/users/<user>/AppData/Local/Temp/TreeSheets-agent-<user>-<pid>.port`.
- `eval -f /host/path.lobster` works: the client converts the path to a
  Windows path that Wine can open (`winepath -w`, or `Z:\...` if `winepath`
  is missing). The error label then shows that Windows path.
- **Closing the window with unsaved changes shows an "are you sure?" prompt
  whose window title is empty**: `wmctrl -l` lists it as a window with a
  blank name (class `treesheets.exe`), not under the main window's title.
  Until someone answers it, the app doesn't exit and the `.port`/`.token`
  files stay. Answer it rather than killing the process; that leaves a stale
  autosave file behind, see below.

### Quitting an instance

Close a test instance through its window (`wmctrl -c <window-id>`, or quit it
on macOS): that removes the endpoint and token files. `SIGTERM`/`kill` skips
that and leaves them behind, which is not a bug (the client ignores them).
`xdotool key ctrl+q` was unreliable in testing.

**A stale autosave file can make the app look hung on launch.** If a
`<name>.tmp` file exists next to `<name>.cts` when that file is (re)opened —
including via TreeSheets' own session restore on startup, not just an
explicit open — `LoadDB()` (`src/system.h` around line 230) pops a blocking
`wxMessageBox`: *"A temporary autosave file exists, would you like to load
it instead?"*. This is a genuinely separate top-level window (title
"Autosave load"), not a child of the main frame, so it's easy to miss in a
`wmctrl -l` grep for the main window's title. While it's open:
  - The tab/document being loaded doesn't finish loading, and normal window
    controls, plus the actual `Ctrl+Q`/close on that frame, **don't get
    ack'd until it's dismissed** — that's what "the app won't quit" usually
    is, not a socket-cleanup bug.
  - The agent socket itself stays responsive for whatever document *is*
    already loaded (`ping` and `eval` both keep working against the
    previously-active tab) — the modal only blocks the one file that's
    mid-load, not the whole process.
  - Dismiss it by clicking **No** (keep the saved file, discard the
    autosave) unless you specifically want the recovered content; after
    that, a normal close/quit works immediately.
  - This is caused by an *ungraceful* prior exit of TreeSheets on that same
    file (crash, `kill -9`, `SIGTERM`) leaving its periodic-autosave `.tmp`
    behind — so it's easy to trigger by accident while testing this skill
    itself (e.g. `pkill`ing a test instance instead of closing it), and then
    hitting it again on your *next* launch since session restore reopens
    the same files. Prefer closing test instances (`wmctrl -c`) over
    killing them to avoid seeding this for next time; if you do end up with
    a stale `.tmp` next to a real document, mention it rather than silently
    deleting — it lives next to the user's actual data.

### No socket (or `.port` file) appears even after a clean launch

The binary most likely predates the agent socket: it starts fine and ignores
`-a`. Nothing can talk to it until it is replaced by a newer release or build,
so check this early instead of debugging the launch. In builds from before
images were compiled in, missing resources could also hang the start behind a
message box.

## Talking to it

Use the bundled client:

```bash
python3 /absolute/path/to/treesheets-agent/scripts/ts_agent.py ping
python3 /absolute/path/to/treesheets-agent/scripts/ts_agent.py eval -c "ts.agent_result(string(1 + 1))"
python3 /absolute/path/to/treesheets-agent/scripts/ts_agent.py eval -f /path/to/script.lobster
```

It finds the endpoint and reads its per-launch token itself (see the table at
the top: the Unix socket, the Windows `.port` file, or a Wine prefix's `.port`
file if no native socket exists) — no setup needed beyond TreeSheets running
with `-a`. It ignores endpoint files left behind by a killed instance (nothing
accepts connections there). If more than one instance is reachable, it lists
them and exits with an error instead of guessing: pick one with `--pid <pid>`,
e.g. the `$!` of an instance you launched yourself (not under Wine, where the
PID in the name is the Windows one), or with `--endpoint <socket or .port file>`
(`--socket` still works as an alias). On Windows, run it with `python` or
`py` instead of `python3` if that is how Python is installed. Pass `--json` (after the subcommand,
e.g. `eval -c "..." --json`) to get the raw `{"ok":...,"error":...,"result":...}`
response instead of the human-readable summary; prefer `--json` when parsing
output programmatically. Exit code is 0 on `ok`, 1 otherwise.

## Several sessions at once

Each connection is independent, but the instance runs one script at a time on
its GUI thread, and every `eval` works on whatever tab is active in the shared
app, with no locking between calls:

- An `eval` that arrives while another script is still running (only possible
  while that script shows a modal dialog, e.g. a Save As) gets
  `{"ok":false,"error":"busy",...}` and is not run. Retry later. `ping` still
  works then.
- Otherwise requests queue. A long `eval` can make another client hit its
  `--timeout`, but that client's request was already sent and may still run
  afterwards: don't assume a timed-out `eval` had no effect.
- Another session can switch tabs (`new_document`, `load_document`) or edit the
  grid between your calls, so re-read positions/sizes in the same `eval` that
  acts on them instead of reusing numbers from an earlier call.
- For work that must not interfere, give each session its own instance
  (`-a -i` with its own throwaway `$HOME`) and address it with `--pid`.

## Writing the Lobster side

Look up the `ts.*` API — navigation (`goto_root`, `goto_child`,
`goto_parent`, `goto_selection`, `goto_column_row`...), reading/writing
cells (`get_text`, `set_text`, `get_note`, `set_note`...), grid ops
(`create_grid`, `insert_column`, `insert_row`, `delete`...), document
creation (`new_document`), styling, images, and more — from whichever of
these is available, in this order:

1. **The running app's own Help > Script reference menu item** — works no
   matter how TreeSheets was installed.
2. **`TS/docs/script_reference.html`**, if you have the source tree — the
   generated, authoritative function reference, no build needed to read it.
3. **The installed copy of that same file** next to wherever TreeSheets put
   its docs (e.g. `Contents/Resources/docs/script_reference.html` inside a
   macOS `.app`; location varies for Linux packages) — search for
   `script_reference.html` under the app's install location if unsure.
4. **Regenerate it straight from the binary**, no source or existing docs
   install required: `<treesheets-binary> -d`. This writes
   `builtin_functions_reference.html` (covering every builtin, not just
   `ts.*`) into a directory derived from that build's own data path, not
   necessarily the current directory or the binary's directory — after
   running it, search for the file (e.g. `find <install-or-build-dir> -name
   builtin_functions_reference.html`) rather than assuming where it landed.
5. Only if you have the source tree and everything above is somehow
   unavailable: read `src/script_interface.h` / `src/lobster_impl.cpp`
   directly.

Other things worth knowing regardless of how you looked up the API:

- `ts.agent_result(s)` is the main addition made for this channel: call it to
  hand a string back in the response's `result` field. Without it, `result`
  is always `""`.
- `ts.close_agent_socket()` closes the socket after the reply to the current
  `eval` is sent, e.g. when the person asks you to disconnect when done. Later
  requests fail until they reopen it (Script → Agent Socket, or restart with `-a`).
- Every `eval` starts back at the document root (`ScriptRun` resets position
  each call). Most mutators (`set_text`, etc.) are no-ops on the root cell
  since it has no parent — `goto_child(n)`/`goto_selection()` first.
- Compile errors come back in `error` in Lobster's usual
  `<label>(<line>): error: ...` format. A bare `eval -c` uses the label
  `"agent"`; `eval -f` uses the real file path.
- `int2` values (from `num_columns_rows()`, or arguments to `delete(...)`)
  print as `int2{x, y}` and are indexed as `v[0]`/`v[1]`; construct one as
  `int2{x, y}`. `create_grid(cols, rows)` only creates a grid if the current
  cell doesn't have one yet — safe to call speculatively. It (like
  `new_document(cols, rows)`) is a runtime error (the `eval` fails) if
  `cols`/`rows` is below 1 or `cols * rows` exceeds 65536; for a bigger grid, create it within that limit and grow it
  with `insert_row`/`insert_column`. Builds from before this check silently
  did nothing instead.
- `goto_child(n)` and `goto_column_row(col, row)` are a runtime error if the
  current cell has no sub-grid or the index is outside of it; check
  `num_children()`/`num_columns_rows()` first when unsure. Older builds
  silently stayed on the current cell, so the script went on in the wrong place.
- The script's current cell is not the UI selection: `goto_selection()` reads
  the selection (`goto_selection(i)` those added with ctrl+click as well, for
  i below `num_selections()`), and `select()` (the current cell) or
  `select_range(int2{x, y}, int2{xs, ys})` (cells in the current cell's grid)
  set it. It's brought into view once the eval is done, which is how to put
  the selection on a cell before sending keys to the window.
- **Locating cells across evals:** `ts.get_path()` returns the current cell's
  child indices from the root (`[4, 1]`, see `goto_child`), and
  `ts.goto_path(path)` goes back there in a later `eval` (runtime error if the
  path isn't in the document). `ts.find_text(text, ignorecase)` returns the
  paths of all cells in the current cell's subtree whose text contains `text`,
  so search once and report or revisit the hits instead of walking the tree.
  To go to one cell whose whole text is known (e.g. a date heading),
  `ts.find_exact(text)` makes the first exact match current and is much
  faster: about 1 ms against about 90 ms for `find_text` in a 2 MB document.
  Many `find_text` calls in one `eval` can exceed the client's `--timeout`.
- **Reading and writing in bulk, instead of cell by cell:**
  - `ts.get_subtree_text(format)` returns the current cell's whole subtree in
    one call: 0 = indented text, 1 = CSV (sub-grids are left out), 2 = XML
    (with styles), 3 = JSON (a cell is its text, or
    `{"text": ..., "grid": [[row 0 cells], ...]}` if it has a grid, nested
    to any depth). Prefer 3 when you parse the result.
  - `ts.set_row_text(r, ["a", "b"])` sets the texts of row `r` of the current
    grid from column 0 on (fewer texts than columns leave the rest unchanged).
  - `ts.insert_row(r)` gives the new row the style of the row before it (row 0
    takes the style of the one after it). That is wrong when row `r - 1` is a
    header: pass `ts.insert_row(r, true)` to take the style of the row after
    it instead (same for `insert_column`). Then fill the row with
    `set_row_text`.
  - `ts.sort_selection(descending)` sorts the rows of a `select_range` by
    their text, and `ts.copy_current()` / `ts.paste_into_current()` copy a
    cell with its subtree, e.g. to reuse a template row.
  - `ts.indent_selection()` / `ts.outdent_selection()` move the cells of a
    `select_range` a level down (into the cell before them) or up (after their
    parent; the cells that follow them become children of the last one), and
    keep them selected, so they can be called repeatedly. A runtime error if
    that isn't possible. Newer than the rest, too.
  - `ts.undo()` / `ts.redo()` undo/redo the last edit. All changes of one
    `eval` are one undo step, so a `ts.undo()` in the next `eval` rolls back
    the whole previous script (unless the user edited in between). That is
    only in memory: keep a file copy before large changes to a saved
    document anyway.
  `likenext`, `set_row_text` and format 3 are newer than the rest: in an
  older build, the call fails with a compile error or, for format 3,
  returns plain text.
- **Checking what the user sees without screenshots:**
  `ts.export_image(path)` saves the current cell as drawn in the current view
  as a PNG (the whole view for `ts.goto_view()`), false if it isn't drawn
  there (folded, or outside the zoomed-in cell). For real input tests,
  `let pos, size = ts.get_screen_rect()` gives where the cell is on the
  screen, to aim `xdotool mousemove` at; changes to the view the same eval
  makes (`select()`) show only afterwards, so ask in a later eval.
- `ts.is_modified()` tells whether the current document has unsaved changes,
  e.g. before closing a test instance or switching away.
- **The currently open document is very likely real user data** (TreeSheets
  restores the last session's open files on launch, `-a`/`-i` don't change
  that) — check `ts.get_filename()` first. To experiment with a grid without
  touching existing content: `insert_column(xs)` (or `insert_row(ys)`) at the
  end of the root grid, `goto_column_row(xs, 0)` into the new cell, do the
  work there, then `goto_root(); delete(int2{xs, 0}, int2{1, ys})` — deleting
  a fully-emptied column/row also removes it, so this restores the original
  shape exactly. Or use `ts.new_document(cols, rows)` to open a fresh,
  unsaved tab instead of touching whatever's already open.
- **Reading or writing another open document** (e.g. reading a list from one
  file into a planner in another): `ts.get_open_filenames()` lists the open
  tabs' paths (`""` for a never-saved one). `ts.load_document(path, "")` on a
  file that is already open switches to its tab instead of loading it again,
  so its unsaved changes are kept; any path to the same file works (relative,
  `..`, symlinks). Switch back the same way within the same `eval`:
  `let home = ts.get_filename()`, `ts.load_document(other, "")`, read,
  `ts.load_document(home, "")`, write. The tab really changes in the UI, and
  stays changed if the script fails in between. Builds before this change
  matched only the identical path string; any other path loaded a second copy.
- **To test this skill itself (launching/killing instances, exercising quit
  behavior, etc.) without any risk to real documents**, launch with an
  isolated, throwaway `$HOME`/`$XDG_CONFIG_HOME` instead of relying on
  `-i` alone — `-i` only forces a *new process*, it does nothing to stop
  that process from reading the normal config and restoring the same real
  session tabs. E.g.:
  `HOME=/tmp/ts_test_home XDG_CONFIG_HOME=/tmp/ts_test_home/.config
  ./TreeSheets -a -i`. With no prior config there, it opens fresh (the
  bundled tutorial doc) instead of session-restoring the user's real files,
  and anything the test does — including intentionally crashing it to
  reproduce autosave-dialog behavior — stays inside that throwaway
  directory. Delete the throwaway `$HOME` afterward.
- **Saving:** `ts.save_document_as(filename)` writes to the given path without
  a dialog, makes it the document's filename, and appends `.cts` if there is no
  extension. `ts.save_document(false)` saves a document that has a filename,
  also without a dialog. **Without a filename, or with `true`, it shows a
  Save As dialog that blocks the `eval` and the whole app** until a person
  answers it, so never call it that way from an unattended script. Both return
  false on failure.

If an `eval` seems to hang or drop its response with no error, check first:
shell-quoting mangling a `-c` inline script if you didn't write it
to a file, or a trailing `save_document(...)` call left over from a
copy-pasted script, which pops a **blocking native Save-As dialog** if the
document has no filename yet (see above) and looks identical to a full app
hang, `ping` included, from the outside.

## Protocol reference

Only needed if not using the script. Newline-delimited JSON over the Unix
domain socket (or, on Windows, a TCP connection to `127.0.0.1:<port from the
.port file>`), one request per line in, one response per line out:

```
-> {"id":"1","token":"<token>","cmd":"ping"}
<- {"id":"1","ok":true,"error":"","result":"pong"}

-> {"id":"2","token":"<token>","cmd":"eval","code":"ts.agent_result(string(1+1))"}
<- {"id":"2","ok":true,"error":"","result":"2"}

-> {"id":"3","token":"<token>","cmd":"eval","file":"/path/to/script.lobster"}
<- {"id":"3","ok":true,"error":"","result":""}
```

`code` takes precedence over `file` if both are given. A wrong `token` gets
`{"ok":false,"error":"bad token",...}`; an `eval` while a script is already
running gets `{"ok":false,"error":"busy",...}`; no document open gets
`{"ok":false,"error":"no document open",...}`.
