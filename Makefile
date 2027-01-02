GAME   ?= ../work/gog/app
CC      = clang
VERSION = 1.1.0
COMMON  = -fno-strict-aliasing -fwrapv -ffp-contract=off -Iruntime -Igenerated
# macOS 15 or later; tools/libs.sh builds SDL3 and FFmpeg for that in libs/mac
MACMIN  = -arch arm64 -mmacosx-version-min=15.0
CFLAGS  = $(COMMON) -O1 -g1 $(MACMIN)
PKG     = PKG_CONFIG_LIBDIR=libs/mac/lib/pkgconfig pkg-config
SDLC   := $(shell $(PKG) --cflags sdl3 libavformat libavcodec libswresample libswscale libavutil)
SDLL   := $(shell $(PKG) --libs sdl3 libavformat libavcodec libswresample libswscale libavutil)
GENSRC  = $(wildcard generated/*.c)
RUN     = main lot sps morph gpu kernel user ddraw video mss bink net pad quests art
OBJ     = $(GENSRC:generated/%.c=build/gen/%.o) $(RUN:%=build/%.o)
# Recomp Achievements
ACH     = third_party/rl-achievements/sdk
ACHSRC  = $(ACH)/src/rl_achievements.c $(ACH)/src/rl_ra.c $(ACH)/src/rl_ra_http.c $(ACH)/third_party/cjson/cJSON.c $(wildcard $(ACH)/third_party/rcheevos/src/runtime/*.c $(ACH)/third_party/rcheevos/src/util/*.c)
ACHOBJ  = $(notdir $(ACHSRC:.c=.o))
ACHF    = -O2 -w -DRC_DISABLE_LUA -I$(ACH)/include -I$(ACH)/third_party/rcheevos/include -I$(ACH)/third_party/rcheevos/src -I$(ACH)/third_party/cjson
COMMON += -I$(ACH)/include -DTOD_VERSION='"$(VERSION)"'
vpath %.c $(sort $(dir $(ACHSRC)))
all: build/throne
translate:
	python3 tools/recomp.py $(GAME) generated --extra extra.txt --patches patches.txt
build/throne: $(OBJ) $(ACHOBJ:%=build/ach_%)
	$(CC) $(MACMIN) -o $@ $^ $(SDLL)
build/gen/%.o: generated/%.c runtime/recomp.h Makefile | build
	$(CC) $(CFLAGS) -w -c $< -o $@
build/ach_%.o: %.c Makefile | build
	$(CC) $(MACMIN) $(ACHF) -c $< -o $@
build/%.o: runtime/%.c runtime/*.h Makefile | build
	$(CC) $(CFLAGS) $(SDLC) -Ibuild -Wall -Wno-unused-function -c $< -o $@
build/morph.o: runtime/morph.c runtime/morph.h Makefile | build
	$(CC) $(CFLAGS) -O3 -ffast-math -Wall -c $< -o $@
build/gpu.o: build/shaders.h
build/sps.o: build/sides.h
# the title screen's sides, kept in the program
build/sides.h: assets/title-sides.png | build
	cd assets && xxd -i title-sides.png > ../$@
build/shaders.h: shaders/quad.vert shaders/quad.frag shaders/conv.comp shaders/wino.comp Makefile | build
	for s in vert frag; do glslangValidator -V --target-env vulkan1.0 --quiet -o build/$$s.spv shaders/quad.$$s && spirv-cross --msl --msl-version 20300 build/$$s.spv --output build/$$s.msl && spirv-cross --hlsl --shader-model 51 build/$$s.spv --output build/$$s.hlsl || exit 1; done
# SDL wants Metal's buffers in this order: uniforms, read only, read and write
	for s in conv forward multiply back; do f=wino; [ $$s = conv ] && f=conv; glslangValidator -V --target-env vulkan1.0 --quiet -D$$(echo $$s | tr a-z A-Z) -o build/$$s.spv shaders/$$f.comp && spirv-cross --hlsl --shader-model 51 build/$$s.spv --output build/$$s.hlsl && \
	  spirv-cross --msl --msl-version 20300 build/$$s.spv | sed -E '/^kernel void/{s/constant P& p \[\[buffer\([0-9]\)/constant P\& p [[buffer(0)/;s/(device W& [_0-9]*) \[\[buffer\([0-9]\)/\1 [[buffer(1)/;s/(device S& [_0-9]*) \[\[buffer\([0-9]\)/\1 [[buffer(2)/;s/(device D& [_0-9]*) \[\[buffer\([0-9]\)/\1 [[buffer(3)/;}' > build/$$s.msl || exit 1; done
# the numbers are halves anyway, and Apple's chips are much faster when they also calculate with them
	sed -i.long -E 's/float4\(float2\((as_type<half2>\(v\.x\))\), float2\((as_type<half2>\(v\.y\))\)\)/half4(\1, \2)/;/float4 k;/!s/float4/half4/g;s/= half4\(0\.0\)/= half4(0.0h)/' build/multiply.msl
	cd build && for f in vert.spv vert.msl vert.hlsl frag.spv frag.msl frag.hlsl conv.spv conv.msl conv.hlsl forward.spv forward.msl forward.hlsl multiply.spv multiply.msl multiply.hlsl back.spv back.msl back.hlsl; do xxd -i $$f; done > shaders.h
build:
	mkdir -p build/gen
.PHONY: all translate
include app.mk
include ports.mk
