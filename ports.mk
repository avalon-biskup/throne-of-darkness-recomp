# The Windows and Linux versions.
WCC     = x86_64-w64-mingw32-gcc
WNAME   = Throne of Darkness for Windows
WDIR    = build/win/$(WNAME)
WZIP   ?= $(GAMES)/RECOMP_WINDOWS/Throne-of-Darkness-$(VERSION)-windows-x64.zip
WOBJ    = $(GENSRC:generated/%.c=build/win/gen_%.o) $(RUN:%=build/win/%.o) $(ACHOBJ:%=build/win/ach_%) build/win/app.o
WFLAGS  = $(COMMON) -O1 -g0 -std=gnu17 -D_FILE_OFFSET_BITS=64 -Ilibs/win/include
WLIBS   = $(foreach l,SDL3 avformat avcodec swresample swscale avutil,libs/win/lib/lib$(l).dll.a) -lws2_32 -lm
build/win:
	mkdir -p $@
build/win/gen_%.o: generated/%.c runtime/recomp.h | build/win
	$(WCC) $(WFLAGS) -w -c $< -o $@
build/win/ach_%.o: %.c | build/win
	$(WCC) $(ACHF) -c $< -o $@
build/win/%.o: runtime/%.c runtime/*.h | build/win
	$(WCC) $(WFLAGS) -Ibuild -Wall -Wno-unused-function -Wno-misleading-indentation -Wno-unused-result -c $< -o $@
build/win/morph.o: runtime/morph.c runtime/morph.h | build/win
	$(WCC) $(WFLAGS) -O3 -ffast-math -Wall -Wno-misleading-indentation -c $< -o $@
build/win/gpu.o: build/shaders.h
build/win/sps.o: build/sides.h
build/win/icon.ico: build/icon.icns win/ico.py | build/win
	python3 win/ico.py build/icon.iconset $@
build/win/app.o: win/app.rc win/app.manifest build/win/icon.ico
	x86_64-w64-mingw32-windres -I build/win -I win $< -o $@
build/win/throne.exe: $(WOBJ) ports.mk
	$(WCC) -o $@ $(WOBJ) $(WLIBS) -mwindows -static -Wl,--stack,16777216 -s
build/win/launcher.exe: launcher/win/launcher.cpp launcher/pc/common.h build/win/app.o
	x86_64-w64-mingw32-g++ -std=gnu++20 -O2 -Wall -municode -mwindows -static -s -o $@ $< build/win/app.o -lgdiplus -lcomctl32 -lole32 -luuid -lshell32 -luxtheme -lgdi32
WINNO   = ../work/src/inno/win
windows: build/win/throne.exe build/win/launcher.exe $(MODEL)
	mkdir -p "$(WDIR)/licenses" "$(GAMES)/RECOMP_WINDOWS"
	cp build/win/throne.exe "$(WDIR)/"
	cp build/win/launcher.exe "$(WDIR)/Throne of Darkness.exe"
	cp libs/win/bin/*.dll $(WINNO)/innoextract.exe assets/header.jpg "$(WDIR)/"
	python3 tools/nopaths.py "$(WDIR)"/*.dll "$(WDIR)"/*.exe
	cp win/README.txt "$(WDIR)/README.txt"
	cp recomplauncher.json "$(WDIR)/"
	cp LICENSE "$(WDIR)/licenses/Throne-of-Darkness-Recomp-LICENSE.txt"
	cp libs/win/*-LICENSE.txt "$(WDIR)/licenses/" && for f in $(WINNO)/license/*; do cp "$$f" "$(WDIR)/licenses/innoextract-$$(basename $$f)"; done
	cp $(MODEL) "$(WDIR)/"
	cp assets/model/*-LICENSE.txt "$(WDIR)/licenses/"
	sh tools/achlic.sh "$(WDIR)/licenses"
	cd build/win && zip -qrX -FS "$(WZIP)" "$(WNAME)"
.PHONY: windows
include linux/linux.mk
