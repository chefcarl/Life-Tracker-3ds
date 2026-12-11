#---------------------------------------------------------------------------------
# LifeTracker 3DS - Makefile (based on the devkitPro 3DS template)
#---------------------------------------------------------------------------------
.SUFFIXES:

ifeq ($(strip $(DEVKITARM)),)
$(error "Please set DEVKITARM in your environment. export DEVKITARM=<path to>devkitARM")
endif

TOPDIR ?= $(CURDIR)
include $(DEVKITARM)/3ds_rules

TARGET          := LifeTracker3DS
BUILD           := build
SOURCES         := source
INCLUDES        := source
ROMFS           := romfs

APP_TITLE       := LifeTracker 3DS
APP_DESCRIPTION := MTG life counter and high roll
APP_AUTHOR      := Chef
ICON            := icon.png

ARCH     := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft
CFLAGS   := -g -Wall -O2 -mword-relocations -ffunction-sections $(ARCH)
CFLAGS   += $(INCLUDE) -D__3DS__
ASFLAGS  := -g $(ARCH)
LDFLAGS   = -specs=3dsx.specs -g $(ARCH) -Wl,-Map,$(notdir $*.map)

LIBS     := -lcitro2d -lcitro3d -lctru -lm
LIBDIRS  := $(CTRULIB)

ifneq ($(BUILD),$(notdir $(CURDIR)))

export OUTPUT   := $(CURDIR)/$(TARGET)
export TOPDIR   := $(CURDIR)
export VPATH    := $(foreach dir,$(SOURCES),$(CURDIR)/$(dir))
export DEPSDIR  := $(CURDIR)/$(BUILD)

CFILES          := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))

export LD       := $(CC)
export OFILES   := $(CFILES:.c=.o)
export INCLUDE  := $(foreach dir,$(INCLUDES),-I$(CURDIR)/$(dir)) \
                   $(foreach dir,$(LIBDIRS),-I$(dir)/include) \
                   -I$(CURDIR)/$(BUILD)
export LIBPATHS := $(foreach dir,$(LIBDIRS),-L$(dir)/lib)

ifneq (,$(wildcard $(ICON)))
	export APP_ICON := $(TOPDIR)/$(ICON)
else
	export APP_ICON := $(CTRULIB)/default_icon.png
endif

export _3DSXFLAGS += --smdh=$(CURDIR)/$(TARGET).smdh
export _3DSXFLAGS += --romfs=$(CURDIR)/$(ROMFS)

.PHONY: all clean cia qr

all: $(BUILD)
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile

$(BUILD):
	@mkdir -p $@

# Installable CIA (needs makerom + bannertool on your PATH)
cia: all
	bannertool makebanner -i cia/banner.png -a cia/audio.wav -o $(BUILD)/banner.bnr
	makerom -f cia -o $(TARGET).cia -elf $(TARGET).elf -rsf cia/app.rsf \
		-icon $(TARGET).smdh -banner $(BUILD)/banner.bnr -exefslogo -target t -DAPP_ROMFS=$(ROMFS)
	@echo "Built $(TARGET).cia"

# Build the CIA, serve it on your LAN and show a QR code for FBI
qr: cia
	python3 tools/serve_qr.py $(TARGET).cia

clean:
	@echo clean ...
	@rm -fr $(BUILD) $(TARGET).3dsx $(OUTPUT).smdh $(TARGET).elf $(TARGET).cia fbi_qr.png

else

DEPENDS := $(OFILES:.o=.d)

$(OUTPUT).3dsx : $(OUTPUT).elf $(OUTPUT).smdh
$(OUTPUT).elf  : $(OFILES)

-include $(DEPENDS)

endif
