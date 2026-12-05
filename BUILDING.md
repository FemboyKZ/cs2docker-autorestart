# Building CS2Docker AutoRestart

## Requirements

- git and make (on Windows, run make from Git Bash, or `.\make` from cmd or PowerShell, which runs it with Git Bash's sh)
- Docker, or Python 3 with [AMBuild](https://github.com/alliedmodders/ambuild) 2.2+ and clang on Linux

## Make

```bash
git clone https://github.com/FemboyKZ/cs2docker-autorestart
cd cs2docker-autorestart
make
```

`make` runs `setup`, `build` and `release`; the targets are in the `Makefile`:

| Target         | Does                                                                                                            |
| -------------- | --------------------------------------------------------------------------------------------------------------- |
| `make setup`   | The submodules, shallow and sparse at their pinned commits, and Metamod:Source's `hl2sdk-manifests` and `khook` |
| `make build`   | Linux in Docker if it runs, else natively on Linux (`output/` / `build/`)                                       |
| `make release` | `dist/autorestart-<version>-linux.zip` from the build, laid out as the release zip                              |
| `make format`  | clang-format over `src/` (`CLANG_FORMAT`, else PATH, else Visual Studio's)                                      |

`make setup` leaves a submodule that is already checked out as it is, wherever it points.
It skips the folders the build doesn't read (most of protobuf, s2sdk's tests, Metamod:Source's loader and samples);
`git -C <dir> sparse-checkout disable` gives a sparse checkout its whole tree.

## Without make

```bash
git clone --recursive https://github.com/FemboyKZ/cs2docker-autorestart
cd cs2docker-autorestart

# Docker (Linux):
docker compose run --rm build

# Native:
mkdir -p build && cd build
python3 ../configure.py --enable-optimize
ambuild
```

The package is in `output/package/` (Docker) or `build/package/` (native).
