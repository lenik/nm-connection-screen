# SPDX-License-Identifier: AGPL-3.0-or-later
# WiX MSI: <pkg>-<ver>.msi
#
# Native Windows: build.cmd → build.ps1 (cmd.exe / PowerShell).
# Linux: optional wixl; otherwise .build-host to Windows.
# Remote Windows: host.sh runs packaging\win32\wix\build.cmd via cmd/ps.

include ../../lib/common.mk

KIND    := wix
OUTDIR  := $(CURDIR)/out
STAGE   := $(CURDIR)/stage
WXS     := $(CURDIR)/product.wxs
FILES   := $(CURDIR)/files.wxs
GEN_WXS := $(CURDIR)/gen-files-wxs.py
ARTIFACT := $(OUTDIR)/$(NAME)-$(VERSION).msi

.PHONY: all local wixl clean

all:
	"$(HOST_SH)" run $(KIND) -- $(MAKE) -C "$(CURDIR)" local

local:
ifeq ($(OS),Windows_NT)
	cmd.exe /c "$(CURDIR)/build.cmd" -Name "$(NAME)" -Version "$(VERSION)" -SrcDir "$(SRCDIR)"
else
	@$(MAKE) -C "$(CURDIR)" wixl
endif

# Soft-skip when mingw stage is unavailable (cross bas-c / GTK often missing).
wixl:
	@set -e; \
	mingw_stage="$(CURDIR)/../mingw/stage"; \
	has_stage() { [ -d "$$1" ] && [ -n "$$(find "$$1" -type f 2>/dev/null | head -1)" ]; }; \
	if has_stage "$$mingw_stage"; then \
		: ; \
	elif "$(HOST_SH)" can-local mingw; then \
		$(MAKE) -C "$(CURDIR)/../mingw" local; \
		if ! has_stage "$$mingw_stage"; then \
			echo "wix (wixl): skip (mingw stage empty; cross build unavailable)" >&2; \
			exit 0; \
		fi; \
	else \
		echo "wix (wixl): skip (no mingw stage; cross build unavailable)" >&2; \
		exit 0; \
	fi; \
	$(MAKE) "$(ARTIFACT)"

$(ARTIFACT): $(WXS) $(GEN_WXS)
	mkdir -p "$(OUTDIR)" "$(STAGE)"
	@set -e; \
	rm -rf "$(STAGE)" && mkdir -p "$(STAGE)" && cp -a "$(CURDIR)/../mingw/stage/." "$(STAGE)/"; \
	if command -v heat >/dev/null 2>&1; then \
		heat dir "$(STAGE)" -gg -sfrag -srd -cg AppFiles -dr INSTALLDIR \
			-var var.StageDir -out "$(FILES)"; \
	else \
		python3 "$(GEN_WXS)" "$(STAGE)" "$(FILES)"; \
	fi; \
	if command -v wixl >/dev/null 2>&1; then \
		wixl -D PkgName=$(NAME) -D PkgVersion=$(VERSION) \
			-D StageDir="$(STAGE)" \
			-o "$(ARTIFACT)" "$(WXS)" "$(FILES)"; \
	else \
		echo "wix: on Unix use wixl, or build-host to a Windows machine (cmd/ps)" >&2; \
		exit 1; \
	fi
	@echo "$(ARTIFACT)"

clean:
	rm -rf "$(OUTDIR)" "$(STAGE)" "$(CURDIR)/build" "$(FILES)" "$(CURDIR)"/*.wixobj
