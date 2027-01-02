# The Linux version: built in a container (linux/Dockerfile), as one AppImage.
DOCKER ?= docker
LIMAGE  = Throne_of_Darkness-x86_64.AppImage
LINNO   = ../work/src/inno/linux/innoextract-1.9-linux
# The build machine sees none of the Mac's folders: these go into its volume "tod-src", which keeps the objects between builds.
LSRC    = $(addprefix recomp/,LICENSE Makefile app.mk ports.mk recomplauncher.json generated runtime launcher linux assets third_party tools/achlic.sh build/shaders.h build/sides.h build/linux/throne.png) work/src/inno/linux
LRUN    = --rm --platform linux/amd64 -v tod-src:/src tod-linux
LOBJ    = $(GENSRC:generated/%.c=build/linux/gen_%.o) $(RUN:%=build/linux/%.o) $(ACHOBJ:%=build/linux/ach_%)
LFLAGS  = $(COMMON) -O1 -g0 -std=gnu17 -D_GNU_SOURCE -I/opt/tod/include
LLIBS   = -L/opt/tod/lib -lSDL3 -lavformat -lavcodec -lswresample -lswscale -lavutil -lm -lpthread -ldl -Wl,-rpath,/opt/tod/lib
linux: build/shaders.h build/sides.h build/icon.icns $(MODEL)
	mkdir -p build/linux "$(GAMES)/RECOMP_LINUX"
	cp build/icon.iconset/icon_256x256.png build/linux/throne.png
	cd .. && COPYFILE_DISABLE=1 tar --no-xattrs --exclude '._*' --exclude .DS_Store -cf - $(LSRC) | $(DOCKER) run -i $(LRUN) sh -c 'tar xf - -C /src --no-same-owner && cd /src/recomp && make -j4 linux-inside'
	$(DOCKER) run $(LRUN) cat /src/recomp/build/linux/$(LIMAGE) > build/linux/$(LIMAGE)
	chmod +x build/linux/$(LIMAGE)
	cp build/linux/$(LIMAGE) "$(GAMES)/RECOMP_LINUX/Throne-of-Darkness-$(VERSION)-linux-x86_64.AppImage"
build/linux/gen_%.o: generated/%.c runtime/recomp.h
	gcc $(LFLAGS) -w -c $< -o $@
build/linux/morph.o: runtime/morph.c runtime/morph.h
	gcc $(LFLAGS) -O3 -ffast-math -Wall -Wno-misleading-indentation -c $< -o $@
# shaders.h is made on the Mac and sent along
build/linux/ach_%.o: %.c
	gcc $(ACHF) -D_GNU_SOURCE -c $< -o $@
build/linux/%.o: runtime/%.c runtime/*.h
	gcc $(LFLAGS) -Ibuild -Wall -Wno-unused-function -Wno-misleading-indentation -Wno-unused-result -c $< -o $@
build/linux/throne: $(LOBJ)
	gcc -s -o $@ $^ $(LLIBS)
build/linux/launcher: launcher/linux/launcher.cpp launcher/pc/common.h
	g++ -std=c++20 -O2 -Wall -s -static-libstdc++ -static-libgcc -I/opt/launcher -I/opt/launcher/include -I/opt/launcher/imgui -o $@ $< /opt/launcher/imgui/*.cpp $$(PKG_CONFIG_PATH=/opt/launcher/lib/pkgconfig pkg-config --static --libs sdl3)
linux-inside: build/linux/throne build/linux/launcher
	sh linux/package.sh build/linux/throne build/linux/launcher $(MODEL) $(LINNO) build/linux/$(LIMAGE)
.PHONY: linux linux-inside
