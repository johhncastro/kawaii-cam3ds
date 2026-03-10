#---------------------------------------------------------------------------------
# Kawaii Cam - 3DS Camera Streaming App
#---------------------------------------------------------------------------------

#---------------------------------------------------------------------------------
# TARGET is the name of the output
# BUILD is the directory where object files & intermediate files will be placed
# SOURCES is a list of directories containing source code
# DATA is a list of directories containing data files
# INCLUDES is a list of directories containing header files
#---------------------------------------------------------------------------------
TARGET		:=	KawaiiCam
BUILD		:=	build
SOURCES		:=	source
DATA		:=	data
INCLUDES	:=	include
ROMFS		:=	romfs

#---------------------------------------------------------------------------------
# DevkitPro setup
#---------------------------------------------------------------------------------
ifeq ($(strip $(DEVKITPRO)),)
	DEVKITPRO := /opt/devkitpro
endif

ifeq ($(strip $(DEVKITARM)),)
	DEVKITARM := $(DEVKITPRO)/devkitARM
endif

#---------------------------------------------------------------------------------
# Toolchain
#---------------------------------------------------------------------------------
PREFIX		:=	$(DEVKITARM)/bin/arm-none-eabi-

CC		:=	$(PREFIX)gcc
CXX		:=	$(PREFIX)g++
AS		:=	$(PREFIX)as
AR		:=	$(PREFIX)gcc-ar
OBJCOPY		:=	$(PREFIX)objcopy
STRIP		:=	$(PREFIX)strip
NM		:=	$(PREFIX)gcc-nm
LD		:=	$(CXX)

#---------------------------------------------------------------------------------
# options for code generation
#---------------------------------------------------------------------------------
ARCH	:=	-march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft

CFLAGS	:=	-g -Wall -O2 -mword-relocations \
			-ffunction-sections \
			$(ARCH)

CFLAGS	+=	$(INCLUDE) -D__3DS__

CXXFLAGS	:= $(CFLAGS) -fno-rtti -fno-exceptions -std=gnu++11

ASFLAGS	:=	-g $(ARCH)
LDFLAGS	=	-specs=3dsx.specs -g $(ARCH) -Wl,-Map,$(notdir $*.map)

# Libraries - citro3d, networking (NO JPEG!)
LIBS	:=	-lctru -lm

#---------------------------------------------------------------------------------
# list of directories containing libraries, this must be the top level containing
# include and lib
#---------------------------------------------------------------------------------
LIBDIRS	:=	$(DEVKITPRO)/libctru $(DEVKITPRO)/portlibs/3ds

#---------------------------------------------------------------------------------
# no real need to edit anything past this point unless you need to add additional
# rules for different file extensions
#---------------------------------------------------------------------------------
ifneq ($(BUILD),$(notdir $(CURDIR)))
#---------------------------------------------------------------------------------

export OUTPUT	:=	$(CURDIR)/$(TARGET)
export TOPDIR	:=	$(CURDIR)

export VPATH	:=	$(foreach dir,$(SOURCES),$(CURDIR)/$(dir)) \
			$(foreach dir,$(DATA),$(CURDIR)/$(dir))

export DEPSDIR	:=	$(CURDIR)/$(BUILD)

CFILES		:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))
CPPFILES	:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.cpp)))
SFILES		:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.s)))
BINFILES	:=	$(foreach dir,$(DATA),$(notdir $(wildcard $(dir)/*.*)))

export OFILES	:=	$(addsuffix .o,$(BINFILES)) \
			$(CPPFILES:.cpp=.o) $(CFILES:.c=.o) $(SFILES:.s=.o)

export INCLUDE	:=	$(foreach dir,$(INCLUDES),-I$(CURDIR)/$(dir)) \
			$(foreach dir,$(LIBDIRS),-I$(dir)/include) \
			-I$(CURDIR)/$(BUILD)

export LIBPATHS	:=	$(foreach dir,$(LIBDIRS),-L$(dir)/lib)

# 3DSX flags
_3DSXFLAGS := --smdh=$(CURDIR)/$(TARGET).smdh --romfs=$(CURDIR)/$(ROMFS)

.PHONY: $(BUILD) clean all

#---------------------------------------------------------------------------------
all: $(BUILD)

$(BUILD):
	@[ -d $@ ] || mkdir -p $@
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile

#---------------------------------------------------------------------------------
clean:
	@echo clean ...
	@rm -fr $(BUILD) $(TARGET).3dsx $(OUTPUT).smdh $(TARGET).elf

#---------------------------------------------------------------------------------
# CIA Build Configuration
#---------------------------------------------------------------------------------
# Title ID must be unique (8 hex digits)
# Homebrew range: 00040000xxxxxxxx
# Using CAFE00 as a placeholder - user should change this for production
CIA_UNIQUE_ID	:= CAFE00
CIA_TITLE_ID	:= 00040000$(CIA_UNIQUE_ID)0000
CIA_TARGET	:= $(TARGET).cia

# Use default devkitpro icon (48x48 PNG) - replace with custom icon if desired
CIA_ICON_PNG	:= $(DEVKITPRO)/libctru/default_icon.png

.PHONY: cia clean_cia

# CIA build target
# Using the RSF file for full control over metadata
cia: $(CIA_TARGET)

$(CIA_TARGET): $(OUTPUT).elf $(CIA_ICON_PNG) $(CURDIR)/$(TARGET).rsf
	@echo "Building CIA: $(CIA_TARGET)"
	@$(CURDIR)/makerom -f cia -target t -exefslogo \
		-elf $(OUTPUT).elf \
		-icon $(CIA_ICON_PNG) \
		-rsf $(CURDIR)/$(TARGET).rsf \
		-major 1 -minor 0 -micro 0 \
		-o $(CIA_TARGET)
	@echo "CIA built: $(CIA_TARGET)"

clean_cia:
	@echo "Cleaning CIA build artifacts..."
	@rm -f $(CIA_TARGET)

#---------------------------------------------------------------------------------
else

DEPENDS	:=	$(OFILES:.o=.d)

#---------------------------------------------------------------------------------
# main targets
#---------------------------------------------------------------------------------
all	:	$(OUTPUT).3dsx

$(OUTPUT).3dsx	:	$(OUTPUT).elf $(OUTPUT).smdh
	@echo creating $(notdir $@)
	@$(DEVKITPRO)/tools/bin/3dsxtool $(OUTPUT).elf $(OUTPUT).3dsx $(_3DSXFLAGS)

$(OUTPUT).smdh:
	@echo creating $(notdir $@)
	@$(DEVKITPRO)/tools/bin/smdhtool --create "Kawaii Cam" "3DS Camera Streamer" "johhncastro" "$(DEVKITPRO)/libctru/default_icon.png" $@

$(OUTPUT).elf	:	$(OFILES)
	@echo linking $(notdir $@)
	@$(LD) $(LDFLAGS) $(OFILES) $(LIBPATHS) $(LIBS) -o $@

#---------------------------------------------------------------------------------
# you need a rule like this for each extension you use as binary data
#---------------------------------------------------------------------------------
%.bin.o	:	%.bin
#---------------------------------------------------------------------------------
	@echo $(notdir $<)
	@$(bin2o)

-include $(DEPSDIR)/*.d

#---------------------------------------------------------------------------------------
endif
#---------------------------------------------------------------------------------------
