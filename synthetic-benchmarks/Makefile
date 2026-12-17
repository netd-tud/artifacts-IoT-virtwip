CONFIG_DIR := ./configs
MEMORY_DIR := ./data/memory
RUNTIME_DIR := ./data/runtime

.DEFAULT_GOAL := all

$(CONFIG_DIR)/nrf-config-limited.yaml: $(CONFIG_DIR)/nrf-config.yaml
	@# The log keeps the "=== <benchmark> for <env> VAR=value ===" lines: if the
	@# run dies before writing the CSV, `update_config.py log --source <log>`
	@# still gets the values measured so far.
	bash -o pipefail -c 'PYTHONUNBUFFERED=1 ./scripts/run_script.py measure --config $< --output $(MEMORY_DIR)/memory_requirements.csv 2>&1 | tee $(MEMORY_DIR)/memory_requirements.log'
	cp $< $@
	./scripts/update_config.py csv --source $(MEMORY_DIR)/memory_requirements.csv --output $@ --margin 1.1

$(MEMORY_DIR)/dynamic_memory.csv: $(CONFIG_DIR)/nrf-config-limited.yaml
	./scripts/run_script.py alloc --config $< --output $@

$(MEMORY_DIR)/section_sizes.csv: $(CONFIG_DIR)/nrf-config-limited.yaml
	./scripts/run_memory.py --config $< --output $@ --mappings scripts/symbol-mappings.yml

$(RUNTIME_DIR)/gc_pressure_runtime.csv: $(CONFIG_DIR)/nrf-config-limited.yaml
	./scripts/run_script.py gc_pressure --config $< --output $@

$(RUNTIME_DIR)/bench_runtime.csv: $(CONFIG_DIR)/nrf-config-limited.yaml
	./scripts/run_script.py runtime --config $< --output $@

clean-config:
	rm -f $(CONFIG_DIR)/nrf-config-limited.yaml
	rm -f $(MEMORY_DIR)/memory_requirements.csv
	rm -f $(MEMORY_DIR)/memory_requirements.log

clean-dynamic-memory:
	rm -f $(MEMORY_DIR)/dynamic_memory.csv

clean-section-sizes:
	rm -f $(MEMORY_DIR)/section_sizes.csv

clean-gc-pressure:
	rm -f $(RUNTIME_DIR)/gc_pressure_runtime.csv

clean-runtime-nrf:
	rm -f $(RUNTIME_DIR)/bench_runtime.csv

clean-mem: clean-dynamic-memory clean-section-sizes

clean-runtime: clean-runtime-nrf clean-gc-pressure

clean-bin:
	@rm -rf femto-container/bin jerryscript/bin lua/bin micro-bpf/bin micropython/bin native/bin wamr/bin uvm32/bin RIOT/build
	@echo "Deleted the RIOT build directory and all application bin directories."

mrproper: clean-config clean-mem clean-runtime
	@echo "All generated files have been cleaned."

jupyter: $(MEMORY_DIR)/section_sizes.csv $(MEMORY_DIR)/dynamic_memory.csv $(RUNTIME_DIR)/gc_pressure_runtime.csv $(RUNTIME_DIR)/bench_runtime.csv
	cd ./analysis; \
	jupyter lab

all: jupyter

# Not part of `all`: runs the benchmarks on the desktop (native, Lua, node --jitless),
# see "Desktop runtimes" in README.md.
.PHONY: desktop
desktop:
	./run_all.sh $(RUNTIME_DIR)/desktop_runtime.csv

debug:
	./scripts/run_script.py runtime --config $(CONFIG_DIR)/nrf-config-debug.yaml --output /tmp/runtime.csv
