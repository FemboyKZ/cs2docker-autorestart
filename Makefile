# make            setup, build, release
# make setup      the submodules shallow and sparse at their pinned commits, plus Metamod:Source's hl2sdk-manifests and khook, as CI checks them out
# make build      Linux in docker if it runs, else natively on a Linux host (cs2docker is Linux only, so CI builds no Windows)
# make release    dist/autorestart-<git describe>-linux.zip from the build, the package CI uploads
# make format     clang-format -i on src/ (CLANG_FORMAT, else PATH, else Visual Studio's C++ Clang tools)
# Recipes are POSIX sh and GNU make 3.81 (GnuWin32's make on Windows runs them in Git Bash's sh).

# From cmd or PowerShell (no MSYSTEM, which Git Bash sets) each goal reruns in Git Bash.
ifeq ($(OS)$(MSYSTEM),Windows_NT)

$(or $(MAKECMDGOALS),all):
	@"$(subst /libexec/git-core,/../bin/bash.exe,$(shell git --exec-path))" -c "make --no-print-directory $@"

else

ifeq ($(OS),Windows_NT)
PYTHON ?= python
else
PYTHON ?= python3
endif

.PHONY: all setup build release clean-dist format

all: setup build release

setup:
	sh setup.sh

build:
	@if docker info >/dev/null 2>&1; then \
		docker compose run --rm build; \
	elif [ "$$(uname -s)" = Linux ]; then \
		sh build.sh; \
	else \
		echo "build: skipped, docker isn't running and this isn't a Linux host"; \
	fi

# Docker builds into output/, a native build into build/.
release: clean-dist
	@ver=$$(git describe --tags --always); pkg=; bin=; \
	for d in output build; do \
		set -- $$d/package/addons/*/bin/linuxsteamrt64/*; \
		if [ -f "$$1" ] && { [ -z "$$bin" ] || [ "$$1" -nt "$$bin" ]; }; then pkg=$$d/package; bin=$$1; fi; \
	done; \
	if [ -z "$$pkg" ]; then echo "release: no build found, run make build"; exit 1; fi; \
	if [ -n "$$(find src AMBuildScript AMBuilder PackageScript plugin-metadata.json -newer $$bin -type f | head -n 1)" ]; then \
		echo "release: warning, $$bin is older than the sources: run make build"; \
	fi; \
	$(PYTHON) -c "import shutil, sys; print(shutil.make_archive(*sys.argv[1:]))" \
		dist/autorestart-$$ver-linux zip $$pkg

clean-dist:
	rm -rf dist

format:
	@cf="$(CLANG_FORMAT)"; \
	[ -n "$$cf" ] || cf=$$(command -v clang-format 2>/dev/null); \
	vswhere="/c/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe"; \
	if [ -z "$$cf" ] && [ -f "$$vswhere" ]; then \
		vs=$$("$$vswhere" -latest -products '*' -property installationPath); \
		[ -z "$$vs" ] || cf="$$(cygpath -u "$$vs")/VC/Tools/Llvm/x64/bin/clang-format.exe"; \
		[ -f "$$cf" ] || cf=; \
	fi; \
	if [ -z "$$cf" ]; then echo "format: no clang-format (CLANG_FORMAT, PATH, or Visual Studio's C++ Clang tools)"; exit 1; fi; \
	"$$cf" --version; \
	find src \( -name '*.cpp' -o -name '*.h' \) -exec "$$cf" -i {} +

endif

