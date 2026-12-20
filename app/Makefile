# The app version comes from VERSION below (Beta): the window title, the update check and the package all use it.
# Build on Linux with OpenOrbis v0.5.4:  make OO_PS4_TOOLCHAIN=/path/to/PS4Toolchain
UPDATE_REPO ?= Nienkie/ModBeats
ifdef ALPHA
TITLE      := ModBeats (Beta)
VERSION    := 1.1
TITLE_ID   := MODA00001
CONTENT_ID := IV0000-MODA00001_00-MODBEATSALPHA000
DEFS       := -include stdbool.h -DMB_ALPHA -DMB_VERSION=\"$(VERSION)\" -DMB_UPDATE_REPO=\"$(UPDATE_REPO)\"
EXTRA_SRC  := net.c web.c update.c cover.c queue.c
UI_SRC     := ui2.c
EXTRA_LIBS := -lSceNet -lSceSsl -lSceHttp -lSceImeDialog
else
TITLE      := ModBeats
VERSION    := 1.06
TITLE_ID   := MODB00001
CONTENT_ID := IV0000-MODB00001_00-MODBEATS00000000
DEFS       :=
EXTRA_SRC  :=
UI_SRC     := ui.c
EXTRA_LIBS :=
endif
S := $(OO_PS4_TOOLCHAIN)
BIN := $(S)/bin/linux
SRC := main.c core.c $(UI_SRC) media.c audio.c GoldHEN.c Syscall.c $(EXTRA_SRC)
CONV := mbconv mbv4 mbaudio vorbis_impl mbjson mbmap mbclean mbcolor mbbundle mbunity mbutil
OBJ := $(SRC:%.c=obj/%.o) $(CONV:%=obj/conv_%.o) obj/conv_LzmaDec.o
CFLAGS := --target=x86_64-pc-freebsd12-elf -fPIC -funwind-tables -c -O2 -Wall -isysroot $(S) -isystem $(S)/include -I. -I../conv $(DEFS)
LIBS := -lc -lkernel -lSceVideoOut -lScePad -lSceUserService -lSceSystemService -lSceAudioOut -lSceMsgDialog -lSceCommonDialog -lSceSysmodule $(EXTRA_LIBS)
PKG := $(CONTENT_ID).pkg
FILES := eboot.bin sce_sys/about/right.sprx sce_sys/param.sfo sce_sys/icon0.png $(wildcard sce_module/*)

all: $(PKG)
plugin_blob.h: ../plugin/modbeats.prx blob.py
	python3 blob.py $< $@
obj/%.o: %.c core.h ui.h font2.h cover.h media.h audio.h sha256.h net.h web.h queue.h update.h plugin_blob.h
	@mkdir -p obj
	clang $(CFLAGS) -o $@ $<
obj/conv_%.o: ../conv/%.c $(wildcard ../conv/*.h)
	@mkdir -p obj
	clang $(CFLAGS) -I../conv -w -o $@ $<
obj/conv_LzmaDec.o: ../conv/third_party/LzmaDec.c
	@mkdir -p obj
	clang $(CFLAGS) -I../conv/third_party -w -o $@ $<
eboot.bin: $(OBJ)
	ld.lld -m elf_x86_64 -pie --script $(S)/link.x --eh-frame-hdr -L$(S)/lib $(LIBS) $(S)/lib/crt1.o $(OBJ) -o obj/app.elf
	$(BIN)/create-fself -in=obj/app.elf -out=obj/app.oelf --eboot eboot.bin --paid 0x3800000000000011
sce_sys/param.sfo: Makefile
	$(BIN)/PkgTool.Core sfo_new $@
	$(BIN)/PkgTool.Core sfo_setentry $@ APP_TYPE --type Integer --maxsize 4 --value 1
	$(BIN)/PkgTool.Core sfo_setentry $@ APP_VER --type Utf8 --maxsize 8 --value '$(VERSION)'
	$(BIN)/PkgTool.Core sfo_setentry $@ ATTRIBUTE --type Integer --maxsize 4 --value 0
	$(BIN)/PkgTool.Core sfo_setentry $@ CATEGORY --type Utf8 --maxsize 4 --value 'gd'
	$(BIN)/PkgTool.Core sfo_setentry $@ CONTENT_ID --type Utf8 --maxsize 48 --value '$(CONTENT_ID)'
	$(BIN)/PkgTool.Core sfo_setentry $@ DOWNLOAD_DATA_SIZE --type Integer --maxsize 4 --value 0
	$(BIN)/PkgTool.Core sfo_setentry $@ SYSTEM_VER --type Integer --maxsize 4 --value 0
	$(BIN)/PkgTool.Core sfo_setentry $@ TITLE --type Utf8 --maxsize 128 --value '$(TITLE)'
	$(BIN)/PkgTool.Core sfo_setentry $@ TITLE_ID --type Utf8 --maxsize 12 --value '$(TITLE_ID)'
	$(BIN)/PkgTool.Core sfo_setentry $@ VERSION --type Utf8 --maxsize 8 --value '$(VERSION)'
pkg.gp4: $(FILES)
	$(BIN)/create-gp4 -out $@ --content-id=$(CONTENT_ID) --files "$(FILES)"
$(PKG): pkg.gp4
	$(BIN)/PkgTool.Core pkg_build $< .
clean:
	rm -rf obj plugin_blob.h eboot.bin pkg.gp4 sce_sys/param.sfo $(PKG)
