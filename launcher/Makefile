# Mirror's Edge launcher. `make` builds mirrorsedge-launcher.nro (devkitPro: devkitA64, libnx, switch-sdl2,
# switch-sdl2_ttf, switch-sdl2_image, switch-curl); `make linux` builds build-linux/mirrorsedge-launcher to test on a PC
# (sdl2, sdl2_image, sdl2_ttf, zlib, curl). The version is what the updater compares with the latest release's
# (`make linux APP_VERSION=0.0.1` makes a build that finds an update).
.SUFFIXES:

APP_VERSION ?= 1.5.0

ifeq ($(MAKECMDGOALS),linux)
linux:
	@mkdir -p build-linux
	$(CXX) -std=c++17 -O2 -Wall -Wextra -DLAUNCHER_VERSION=\"$(APP_VERSION)\" -o build-linux/mirrorsedge-launcher \
		source/main.cpp source/setup.cpp source/update.cpp \
		$(shell pkg-config --cflags --libs sdl2 SDL2_image SDL2_ttf zlib libcurl) -pthread
.PHONY: linux
else

ifeq ($(strip $(DEVKITPRO)),)
$(error "Please set DEVKITPRO in your environment. export DEVKITPRO=<path to>/devkitpro")
endif

TOPDIR ?= $(CURDIR)
include $(DEVKITPRO)/libnx/switch_rules

TARGET      := mirrorsedge-launcher
BUILD       := build
SOURCES     := source
DATA        :=
INCLUDES    :=
APP_TITLE   := Mirror's Edge Launcher
APP_AUTHOR  := etonedemid
ICON        := icon.jpg
ROMFS       := romfs

ARCH     := -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE
CFLAGS   := -g -Wall -O2 -ffunction-sections $(ARCH) $(DEFINES) \
            $(shell $(DEVKITPRO)/portlibs/switch/bin/aarch64-none-elf-pkg-config --cflags sdl2 SDL2_image SDL2_ttf)
CFLAGS   += $(INCLUDE) -D__SWITCH__ -DLAUNCHER_VERSION=\"$(APP_VERSION)\"
CXXFLAGS := $(CFLAGS) -std=gnu++17
ASFLAGS  := -g $(ARCH)
LDFLAGS   = -specs=$(DEVKITPRO)/libnx/switch.specs -g $(ARCH) -Wl,-Map,$(notdir $*.map)
LIBS     := $(shell $(DEVKITPRO)/portlibs/switch/bin/aarch64-none-elf-pkg-config --libs libcurl SDL2_image SDL2_ttf zlib)
LIBDIRS  := $(PORTLIBS) $(LIBNX)

ifneq ($(BUILD),$(notdir $(CURDIR)))

export OUTPUT   := $(CURDIR)/$(TARGET)
export TOPDIR   := $(CURDIR)
export VPATH    := $(foreach dir,$(SOURCES),$(CURDIR)/$(dir))
export DEPSDIR  := $(CURDIR)/$(BUILD)
CPPFILES        := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.cpp)))
export LD       := $(CXX)
export OFILES   := $(CPPFILES:.cpp=.o)
export INCLUDE  := $(foreach dir,$(LIBDIRS),-I$(dir)/include) -I$(CURDIR)/$(BUILD)
export LIBPATHS := $(foreach dir,$(LIBDIRS),-L$(dir)/lib)
export APP_ICON := $(TOPDIR)/$(ICON)
export NROFLAGS += --icon=$(APP_ICON) --nacp=$(CURDIR)/$(TARGET).nacp --romfsdir=$(CURDIR)/$(ROMFS)

.PHONY: $(BUILD) clean all
all: $(BUILD)

$(BUILD):
	@[ -d $@ ] || mkdir -p $@
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile

clean:
	@rm -fr $(BUILD) $(TARGET).nro $(TARGET).nacp $(TARGET).elf build-linux

else

DEPENDS := $(OFILES:.o=.d)

all: $(OUTPUT).nro
$(OUTPUT).nro: $(OUTPUT).elf $(OUTPUT).nacp
$(OUTPUT).elf: $(OFILES)

-include $(DEPENDS)

endif
endif
