# The Mac app. It holds nothing of the game: its files are imported, and the sharper interface is drawn from them, on the player's computer,
# with the network in assets/model (tools/model.py makes it from Real-ESRGAN's own file).
# Nothing is deleted: files are copied over the ones already there.
# local.mk can set GAMES, the folder the finished packages go to, and DOCKER
-include local.mk
GAMES  ?= $(CURDIR)/build/out
# VERSION, in Makefile, is this recomp's own (the game is GOG's 1.2.18); it is also in assets/Info.plist
APP    ?= $(GAMES)/RECOMP/Throne of Darkness.app
MODEL   = assets/model/model.bin
# innoextract unpacks GOG's installer for the import (tools/innoextract.sh builds it)
INNO   ?= libs/mac/bin/innoextract
BUNDLE  = build/mac/stage.app
STAGE   = $(BUNDLE)/Contents
build/Launcher: $(wildcard launcher/mac/*.swift) runtime/buttons.h | build
	swiftc -O -swift-version 5 -target arm64-apple-macos15.0 -import-objc-header runtime/buttons.h -o $@ $(filter %.swift,$^)
build/icon.icns: assets/icon.png tools/icon.swift | build
	swift tools/icon.swift assets/icon.png build/icon.png
	mkdir -p build/icon.iconset
	for s in 16 32 128 256 512; do sips -z $$s $$s build/icon.png --out build/icon.iconset/icon_$${s}x$$s.png >/dev/null; \
	  sips -z $$((s*2)) $$((s*2)) build/icon.png --out build/icon.iconset/icon_$${s}x$${s}@2x.png >/dev/null; done
	iconutil -c icns build/icon.iconset -o $@
app: build/throne build/Launcher build/icon.icns $(MODEL)
	mkdir -p $(STAGE)/MacOS $(STAGE)/Resources/licenses
	cp LICENSE $(STAGE)/Resources/licenses/Throne-of-Darkness-Recomp-LICENSE.txt
	cp libs/mac/*-LICENSE.txt $(STAGE)/Resources/licenses/
	cp build/throne build/Launcher $(STAGE)/MacOS/
	cp -f $(INNO) $(STAGE)/MacOS/innoextract && chmod 755 $(STAGE)/MacOS/innoextract
	strip -x $(STAGE)/MacOS/throne $(STAGE)/MacOS/Launcher
	cp assets/Info.plist $(STAGE)/
	cp assets/header.jpg build/icon.icns $(STAGE)/Resources/
	cp $(MODEL) $(STAGE)/Resources/
	cp assets/model/*-LICENSE.txt $(STAGE)/Resources/licenses/
	sh tools/achlic.sh $(STAGE)/Resources/licenses
	python3 tools/bundle.py $(STAGE)/MacOS/throne $(BUNDLE)
	python3 tools/bundle.py $(STAGE)/MacOS/innoextract $(BUNDLE)
	python3 tools/nopaths.py $(STAGE)/MacOS/* $(STAGE)/Frameworks/*
	for f in $(STAGE)/Frameworks/*; do codesign -f -s - $$f || exit 1; done
	codesign -f -s - $(STAGE)/MacOS/throne
	codesign -f -s - $(STAGE)/MacOS/innoextract
	codesign -f -s - $(BUNDLE)
	codesign --verify --deep $(BUNDLE)
	mkdir -p "$(GAMES)/RECOMP"
	ditto $(BUNDLE) "$(APP)"
# The same app with recomplauncher.json beside it, as RecompLauncher (https://recomplauncher.com) takes it
MZIP   ?= $(GAMES)/RECOMP/Throne-of-Darkness-$(VERSION)-macos-arm64.zip
MDIR    = build/mac/zip
maczip: app
	mkdir -p $(MDIR)
	ditto $(BUNDLE) "$(MDIR)/Throne of Darkness.app"
	cp recomplauncher.json $(MDIR)/
	ditto -c -k --norsrc --noextattr $(MDIR) "$(MZIP)"
.PHONY: app maczip
