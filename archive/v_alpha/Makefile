# rm2elxnk — top-level Makefile
# Requires WSL with gcc-arm-linux-gnueabihf installed.
# Run: make toolchain  (first time, installs cross-compiler)
#      make            (builds lamp + genie)
#      make deploy     (build + push to RM2)

SHELL   := /usr/bin/env bash
SCRIPTS := scripts

.PHONY: all lamp genie debug \
        clone upstream \
        deploy deploy-lamp deploy-genie deploy-services deploy-enable \
        start stop status \
        start-lamp stop-lamp start-genie stop-genie \
        uninstall uninstall-dry \
        toolchain clean help

# ── Build ──────────────────────────────────────────────────────────────────

all: lamp genie

lamp:
	$(CC) bash $(SCRIPTS)/build.sh lamp

genie:
	$(CC) bash $(SCRIPTS)/build.sh genie

debug:
	bash $(SCRIPTS)/build.sh debug

# Workaround: Makefile CC variable conflicts with script variable
CC :=

# ── Upstream clones ────────────────────────────────────────────────────────

clone upstream:
	bash $(SCRIPTS)/clone_upstream.sh

clone-shallow:
	bash $(SCRIPTS)/clone_upstream.sh --shallow

# ── Deploy to RM2 ─────────────────────────────────────────────────────────

deploy: all
	bash $(SCRIPTS)/deploy.sh

deploy-lamp:
	bash $(SCRIPTS)/deploy.sh lamp

deploy-genie:
	bash $(SCRIPTS)/deploy.sh genie

deploy-services: all
	bash $(SCRIPTS)/deploy.sh --services

deploy-enable: all
	bash $(SCRIPTS)/deploy.sh --enable

# ── Daemon control (triggered from Windows/WSL) ───────────────────────────

start: start-lamp start-genie

start-lamp:
	bash $(SCRIPTS)/start_lamp.sh

start-genie:
	bash $(SCRIPTS)/start_genie.sh

stop: stop-lamp stop-genie

stop-lamp:
	bash $(SCRIPTS)/start_lamp.sh --stop

stop-genie:
	bash $(SCRIPTS)/start_genie.sh --stop

status:
	bash $(SCRIPTS)/start_lamp.sh --status
	bash $(SCRIPTS)/start_genie.sh --status

# ── Cleanup ───────────────────────────────────────────────────────────────

uninstall:
	bash $(SCRIPTS)/uninstall.sh

uninstall-dry:
	bash $(SCRIPTS)/uninstall.sh --dry-run

clean:
	rm -f lamp/lamp_rm2 lamp/lamp_rm2_debug
	rm -f genie/genie_rm2 genie/genie_rm2_debug

# ── Toolchain setup (WSL) ─────────────────────────────────────────────────

toolchain:
	@if command -v apt-get >/dev/null 2>&1; then \
	    sudo apt-get update -qq && \
	    sudo apt-get install -y gcc-arm-linux-gnueabihf g++-arm-linux-gnueabihf \
	                            binutils-arm-linux-gnueabihf; \
	else \
	    echo "Install gcc-arm-linux-gnueabihf for your distro"; exit 1; \
	fi
	@arm-linux-gnueabihf-gcc --version | head -1

# ── Help ──────────────────────────────────────────────────────────────────

help:
	@echo "rm2elxnk — Phase 1: lamp + genie"
	@echo ""
	@echo "First-time setup:"
	@echo "  make toolchain       Install ARM cross-compiler (WSL)"
	@echo "  make clone           Clone upstream rmkit + remarkable_mouse"
	@echo ""
	@echo "Build:"
	@echo "  make                 Build lamp + genie"
	@echo "  make lamp            Build lamp only"
	@echo "  make genie           Build genie only"
	@echo "  make debug           Unstripped debug builds"
	@echo ""
	@echo "Deploy:"
	@echo "  make deploy          Build + SCP to RM2 (/home/root/bin/)"
	@echo "  make deploy-services Also install systemd .service files"
	@echo "  make deploy-enable   Install + enable autostart on boot"
	@echo ""
	@echo "Control:"
	@echo "  make start           Start lamp + genie on RM2"
	@echo "  make stop            Stop lamp + genie on RM2"
	@echo "  make status          Check daemon status + port"
	@echo ""
	@echo "Cleanup:"
	@echo "  make uninstall       Kill daemons + remove all files from RM2"
	@echo "  make uninstall-dry   Show what uninstall would remove"
	@echo "  make clean           Remove local build artifacts"
	@echo ""
	@echo "Environment:"
	@echo "  RM_IP=10.11.99.1     RM2 IP (default; use 192.168.31.55 for WiFi)"
	@echo "  RM_USER=root         SSH user (default: root)"
