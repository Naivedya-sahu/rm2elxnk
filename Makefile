# elxnk/Makefile — build all components
# Run from WSL with cross-compiler installed

HOST ?= 10.11.99.1

.PHONY: all lamp genie penflow-server clean install

all: lamp genie penflow-server

lamp:
	$(MAKE) -C lamp HOST=$(HOST)

genie:
	$(MAKE) -C genie HOST=$(HOST)

penflow-server:
	$(MAKE) -C penflow/server HOST=$(HOST)

install:
	$(MAKE) -C lamp install HOST=$(HOST)
	$(MAKE) -C genie install HOST=$(HOST)
	$(MAKE) -C penflow/server install HOST=$(HOST)
	$(MAKE) -C penflow/server install-raw HOST=$(HOST)

clean:
	$(MAKE) -C lamp clean
	$(MAKE) -C genie clean
	$(MAKE) -C penflow/server clean
