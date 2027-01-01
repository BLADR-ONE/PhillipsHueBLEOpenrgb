.PHONY: help venv install test run once devices server clean

help: ## List available targets (default)
	@grep -E '^[a-zA-Z_-]+:.*## ' Makefile | sed 's/:.*## /|/' | awk -F'|' '{printf "  %-10s %s\n", $$1, $$2}' | sort

venv: ## Create the .venv virtual environment
	@test -d .venv || python3 -m venv .venv

install: venv ## Install the package into .venv (editable)
	.venv/bin/pip install -e .

test: ## Run the test suite
	.venv/bin/python -m pytest -q

run: ## Run the sync service (continuous)
	@test -f config.json || { echo "config.json not found. Run: cp config.example.json config.json  and edit it."; exit 1; }
	.venv/bin/hue-openrgb-sync --config config.json

once: ## Run one sync cycle and exit
	@test -f config.json || { echo "config.json not found. Run: cp config.example.json config.json  and edit it."; exit 1; }
	.venv/bin/hue-openrgb-sync --config config.json --once

devices: ## List OpenRGB source devices and exit
	@test -f config.json || { echo "config.json not found. Run: cp config.example.json config.json  and edit it."; exit 1; }
	.venv/bin/hue-openrgb-sync --config config.json --list-devices

server: ## Start the OpenRGB SDK server (plain --server segfaults on this host)
	openrgb --server --noautoconnect

clean: ## Remove __pycache__, .pytest_cache, and *.egg-info (keeps .venv and config.json)
	rm -rf .pytest_cache
	find . -type d -name __pycache__ -not -path './.venv/*' -exec rm -rf {} +
	rm -rf *.egg-info

.DEFAULT_GOAL := help
