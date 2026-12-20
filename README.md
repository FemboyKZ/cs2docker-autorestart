# CS2Docker AutoRestart

A native **Metamod:Source 2.0** plugin that auto-restarts a CS2 server when a game or plugin update is detected, or at a configured daily time.

Intended to be used with [CS2Docker](https://github.com/FemboyKZ/cs2docker), will not work on its own.

## Behaviour

A restart is due when:

- **Out of date** - `/watchdog/cs2/latest.txt` differs from the `build_ver` env var,
  or a `/watchdog/layers/*/latest.txt` differs from its value when the plugin first loaded.
  Checked every 60 seconds, at each map change and when the last player leaves, and every 30 seconds while hibernating; the log names what changed.
- **Daily restart** - the current UTC time has passed `daily_restart_time` (once per day).

The server then restarts:

- right away if there are **no players**, or once the last player leaves;
- at the **next map change** otherwise, after one chat warning;
- while **hibernating**, within a minute of the restart falling due.

A restart is a process exit, which CS2Docker relaunches. If shutdown stalls, the plugin forces the exit after 60 seconds.
With players online and no map change, a restart can wait indefinitely.

The plugin stays loaded until the process exits (`-z nodelete`): `meta unload`/`meta load` keeps the old code, so a new build of the plugin needs a server restart.

## Configuration

All read from the environment (set by CS2Docker):

| Env var              | Required | Description                                                         |
| -------------------- | -------- | ------------------------------------------------------------------- |
| `build_ver`          | yes      | Current server build version (provided by cs2docker).               |
| `daily_restart_time` | no       | UTC time `HH:mm` (or `HH:mm:ss`) for a daily restart.               |

## Build

See [BUILDING](BUILDING.md)
