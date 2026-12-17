# The udp-bench-riot workflow in the container (see README.md): every target
# runs in the image virtwip-build through ./virtwip-docker, which is built
# first if needed.
#
#   make              missing measurements, then JupyterLab (= make lab)
#   make results      the missing measurements: memory, sweep
#   make build        firmware of $(STACKS) for $(BOARD)/$(UPLINK)/$(FAMILY)
#   make flash term   flash $(STACK) to the node, open its console
#   make native       $(STACK) on native64 over tap0 (host: tapsetup -c 1)
#   make server       the benchmark server (for native nodes)
#   make sweep        a new measurement sweep over USB (host: sudo ./usb_setup.sh)
#   make memory       a new memory measurement (cosy)
#   make tables       the README tables of the newest sweep
#   make shell        a shell in the container
#   make clean        the firmware builds (udp-bench-riot/app/bin)
#   make mrproper     all build outputs and the image (not the measurements)
#
# Variables (make VAR=value): see below. Plain make variables only, so
# `make -j8` does not reach the builds in the container: use JOBS.

WORKSPACE := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
BENCH := $(WORKSPACE)/udp-bench-riot
APP := $(BENCH)/app
ANALYSIS := $(BENCH)/analysis
MEASUREMENTS := $(BENCH)/measurements

IMAGE ?= virtwip-build
# The firmware: build, flash, term
BOARD ?= nrf52840dk
UPLINK ?= usb
FAMILY ?= ipv6
STACKS ?= gnrc lwip virtwip
STACK ?= virtwip
# native: the board
NATIVE_BOARD ?= native64
# parallel jobs of the firmware builds
JOBS ?= $(shell nproc)
# extra make arguments of the firmware builds, e.g. PROFILE=1
APP_ARGS ?=
# arguments of bench_server.py, run_benchmark.py, run_memory.py, tables.py
SERVER_ARGS ?= :: 12346
SWEEP_ARGS ?=
MEMORY_ARGS ?=
TABLES_ARGS ?=
# JupyterLab on http://127.0.0.1:$(LAB_PORT)
LAB_PORT ?= 8888

# The outer make's MAKEFLAGS (its jobserver, its variables) must not reach
# the make in the container.
DOCKER := env -u MAKEFLAGS -u MFLAGS -u MAKELEVEL VIRTWIP_IMAGE=$(IMAGE) \
	$(WORKSPACE)/virtwip-docker
RUN := $(DOCKER)
HW := $(DOCKER) --hw
APP_MAKE := make -C $(APP) -j$(JOBS) $(APP_ARGS)

# Rebuilt when one of the files it is made of changes
IMAGE_STAMP := $(WORKSPACE)/.virtwip-image
IMAGE_SRC := $(WORKSPACE)/Dockerfile $(WORKSPACE)/entrypoint.sh \
	$(WORKSPACE)/requirements-riot.txt $(ANALYSIS)/requirements.txt

# Finished measurements. A sweep: results.csv without INCOMPLETE (make sweep
# writes it first and removes it once run_benchmark.py succeeded; results.csv
# is written from the start). A memory measurement: memory.csv (written at
# the end).
SWEEP_DONE = $(filter-out \
	$(patsubst %/INCOMPLETE,%/results.csv,$(wildcard $(MEASUREMENTS)/usb-*/INCOMPLETE)), \
	$(wildcard $(MEASUREMENTS)/usb-*/results.csv))
MEMORY_DONE = $(wildcard $(MEASUREMENTS)/memory-*/memory.csv)

.PHONY: all lab results image shell build flash term native server sweep \
	memory tables clean mrproper help

all: lab

help:
	@sed -n '/^#   make/s/^#   //p' $(lastword $(MAKEFILE_LIST))

image: $(IMAGE_STAMP)

$(IMAGE_STAMP): $(IMAGE_SRC)
	VIRTWIP_IMAGE=$(IMAGE) $(WORKSPACE)/virtwip-docker build --analysis
	touch $@

lab: results
	cd $(ANALYSIS) && VIRTWIP_DOCKER_ARGS="-p 127.0.0.1:$(LAB_PORT):$(LAB_PORT) $$VIRTWIP_DOCKER_ARGS" \
		$(RUN) jupyter lab --no-browser --ip=0.0.0.0 --port=$(LAB_PORT) \
		--ServerApp.root_dir=$(ANALYSIS)

# Memory first: it needs no board, the sweep fails without one
results: $(IMAGE_STAMP)
	$(if $(MEMORY_DONE),,$(MAKE) memory)
	$(if $(SWEEP_DONE),,$(MAKE) sweep)

shell: $(IMAGE_STAMP)
	cd $(BENCH) && $(HW) bash

# GNRC is built IPv6 only: skipped for another FAMILY
build: $(IMAGE_STAMP)
	$(RUN) sh -c 'for stack in $(STACKS); do \
		case $$stack-$(FAMILY) in gnrc-ipv4|gnrc-dual) continue ;; esac; \
		$(APP_MAKE) BOARD=$(BOARD) UPLINK=$(UPLINK) FAMILY=$(FAMILY) STACK=$$stack || exit 1; \
	done'

flash: $(IMAGE_STAMP)
	$(HW) $(APP_MAKE) BOARD=$(BOARD) UPLINK=$(UPLINK) FAMILY=$(FAMILY) STACK=$(STACK) flash

term: $(IMAGE_STAMP)
	$(HW) make -C $(APP) BOARD=$(BOARD) UPLINK=$(UPLINK) FAMILY=$(FAMILY) STACK=$(STACK) term

native: $(IMAGE_STAMP)
	$(HW) $(APP_MAKE) BOARD=$(NATIVE_BOARD) UPLINK=radio FAMILY=$(FAMILY) STACK=$(STACK) all term

server: $(IMAGE_STAMP)
	cd $(BENCH) && $(HW) python3 bench_server.py $(SERVER_ARGS)

sweep: $(IMAGE_STAMP)
	out=$(MEASUREMENTS)/usb-$$(date +%Y%m%d-%H%M%S) && \
	mkdir -p $$out && touch $$out/INCOMPLETE && \
	cd $(BENCH) && $(HW) ./run_benchmark.py --out $$out $(SWEEP_ARGS) && \
	rm $$out/INCOMPLETE

memory: $(IMAGE_STAMP)
	cd $(BENCH) && $(RUN) ./run_memory.py $(MEMORY_ARGS)

tables: $(IMAGE_STAMP)
	cd $(ANALYSIS) && $(RUN) python3 tables.py $(TABLES_ARGS)

clean:
	rm -rf $(APP)/bin

# Everything the workflow generates: firmware, RIOT's package and download
# cache (RIOT/build: lwIP and femto copies, cosy, nrfx), Python caches,
# notebook checkpoints and the image. Not the measurements, the figures or
# analysis/.venv.
mrproper: clean
	rm -rf $(WORKSPACE)/RIOT/build
	find $(BENCH) $(WORKSPACE)/femto-container \
		-path $(ANALYSIS)/.venv -prune -o \
		\( -name __pycache__ -o -name .ipynb_checkpoints \) -type d -prune \
		-exec rm -rf {} +
	-docker image rm $(IMAGE)
	rm -f $(IMAGE_STAMP)
