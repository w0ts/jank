# jank shortcuts.
#   make simulator [ARGS="--xiao"]   the live player / emulator page (beat/live/player.py, 127.0.0.1:8791)
#   make flash [IMAGE=path.bin]       build, then install the new image on the running device: the JANK drive if mounted, else MIDI
#                                     (ota.py). With IMAGE=path.bin: install that file, no build.
#   make page                         expand site/src/*.html (+ ui/*) into site/: jank.html (the Manager page, the file the firmware
#                                     embeds), index.html (About), install.html, devices.html (Devices: lists the photos still to come)
#   make publish-page                 publish the COMMITTED pages of main to https://w0ts.github.io/jank/ (runs the Pages workflow)
#   make build                        build the release firmware: XIAO or jank moaudius, told apart at the start (scripts/build.sh auto)
# FW names the firmware checkout, BEAT the beat folder; both default to this checkout (main).

FW     ?= .
BEAT   ?= beat
PY     ?= $(BEAT)/.venv/bin/python
ARGS   ?= --xiao
# make flash builds first and installs that fresh image (scripts/build.sh writes build-auto/jank.bin in the scratch folder);
# with IMAGE=path.bin it installs that file as it is, no build.
SCRATCH ?= $(or $(JANK_SCRATCH),$(FW)/worktrees/jank-scratch)
ifeq ($(origin IMAGE),undefined)
IMAGE      := $(SCRATCH)/build-auto/jank.bin
FLASH_DEPS := build
endif

.PHONY: simulator flash build page publish-page

simulator:
	cd $(BEAT) && .venv/bin/python -m live.player $(ARGS)

flash: $(FLASH_DEPS)
	@[ -f "$(IMAGE)" ] || { echo "no image: $(IMAGE) (make flash IMAGE=path.bin)"; exit 2; }
	FW_DIR=$(abspath $(FW)) PY=$(abspath $(PY)) bash scripts/flash.sh $(abspath $(IMAGE))

build:
	cd $(FW) && bash scripts/build.sh auto

page: site/jank.html site/index.html site/install.html site/devices.html site/manual.html

site/jank.html: site/src/jank.html $(wildcard ui/*) scripts/inline_ui.py
	python3 scripts/inline_ui.py site/src/jank.html -o site/jank.html

site/index.html: site/src/index.html ui/common.css scripts/inline_ui.py
	python3 scripts/inline_ui.py site/src/index.html -o site/index.html

site/install.html: site/src/install.html ui/common.css ui/beatw.js ui/midiota.js ui/flavour.js scripts/inline_ui.py
	python3 scripts/inline_ui.py site/src/install.html -o site/install.html

site/manual.html: site/src/manual.html ui/common.css scripts/inline_ui.py
	python3 scripts/inline_ui.py site/src/manual.html -o site/manual.html

site/devices.html: site/src/devices.html $(wildcard site/src/devparts/*) ui/common.css scripts/inline_ui.py scripts/photo_todo.py
	python3 scripts/inline_ui.py site/src/devices.html -o site/devices.html
	python3 scripts/photo_todo.py site/devices.html

# the committed pages to https://w0ts.github.io/jank/: the Pages workflow (the shared w0ts site builder, site.json) on main; it also runs by
# itself when site/ changes on main and after a release
publish-page:
	gh workflow run pages.yml --ref main
