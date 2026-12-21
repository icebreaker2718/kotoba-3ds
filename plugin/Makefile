.SUFFIXES:

ifeq ($(strip $(DEVKITARM)),)
$(error "Please set DEVKITARM in your environment. export DEVKITARM=<path to>devkitARM")
endif

TOPDIR 		?= 	$(CURDIR)
include $(DEVKITARM)/3ds_rules

CTRPFLIB	?=	$(DEVKITPRO)/libctrpf

TARGET		:= 	Kotoba3DS
PLGINFO 	:= 	Kotoba3DS.plgInfo

BUILD		:= 	Build
INCLUDES	:= 	Includes Includes/vocr
SOURCES 	:= 	Sources Sources/core Sources/vocr

#---------------------------------------------------------------------------------
# options for code generation
#---------------------------------------------------------------------------------
ARCH		:=	-march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft

COMMON		:=	$(ARCH) -mword-relocations \
				-fomit-frame-pointer -ffunction-sections -fno-strict-aliasing

# C = the OCR runtime (Sources/vocr): built for speed. C++ = the plugin: built for size.
CFLAGS		:=	$(COMMON) -O2 -std=gnu99 -ffp-contract=off $(INCLUDE) -D__3DS__

CXXFLAGS	:= $(COMMON) -Os $(INCLUDE) -D__3DS__ -fno-rtti -fno-exceptions -std=gnu++17

ASFLAGS		:=	$(ARCH)
LDFLAGS		:= -T $(TOPDIR)/3gx.ld $(ARCH) -Os -Wl,--gc-sections,--strip-discarded,--strip-debug \
				-Wl,--wrap=svcCreateThread,--wrap=_ZN18CTRPluginFramework9Scheduler10InitializeEv \
				-Wl,--wrap=plgLdrInit,--wrap=PLGLDR__FetchEvent

LIBS		:= -lctrpf -lctru
LIBDIRS		:= 	$(CTRPFLIB) $(CTRULIB) $(PORTLIBS)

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

CFILES			:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))
CPPFILES		:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.cpp)))
SFILES			:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.s)))

export LD 		:= 	$(CXX)
export OFILES	:=	$(CPPFILES:.cpp=.o) $(CFILES:.c=.o) $(SFILES:.s=.o)
export INCLUDE	:=	$(foreach dir,$(INCLUDES),-I $(CURDIR)/$(dir) ) \
					$(foreach dir,$(LIBDIRS),-I $(dir)/include) \
					-I $(CURDIR)/$(BUILD)

export LIBPATHS	:=	$(foreach dir,$(LIBDIRS),-L $(dir)/lib)

.PHONY: $(BUILD) clean all

#---------------------------------------------------------------------------------
all: $(BUILD)

$(BUILD):
	@[ -d $@ ] || mkdir -p $@
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile

#---------------------------------------------------------------------------------
clean:
	@echo clean ... 
	@rm -fr $(BUILD) $(OUTPUT).3gx $(OUTPUT)-swap.3gx $(OUTPUT).elf

re: clean all

#---------------------------------------------------------------------------------

else

DEPENDS	:=	$(OFILES:.o=.d)

#---------------------------------------------------------------------------------
# main targets
#---------------------------------------------------------------------------------
.PHONY: both
both: $(OUTPUT).3gx $(OUTPUT)-swap.3gx

$(OUTPUT).3gx $(OUTPUT).elf : $(OFILES)

# Trial (docs/dev-history.md, 2026-12-21): the same program for extended-memory games on an Old 3DS. In shared memory,
# so that Luma can move the plugin to the SD card while the HOME Menu is open. No networking (it needs private memory).
$(OUTPUT)-swap.3gx : $(OUTPUT).elf $(TOPDIR)/$(PLGINFO)
	@echo creating $(notdir $@)
	@sed -e 's/^UsePrivateMemory: true/UsePrivateMemory: false/' -e 's/^SwapNotNeeded: true/SwapNotNeeded: false/' \
		$(TOPDIR)/$(PLGINFO) > swap.plgInfo
	@3gxtool -s $(OUTPUT).elf swap.plgInfo $@

#---------------------------------------------------------------------------------
# you need a rule like this for each extension you use as binary data
#---------------------------------------------------------------------------------
%.bin.o	:	%.bin
#---------------------------------------------------------------------------------
	@echo $(notdir $<)
	@$(bin2o)

#---------------------------------------------------------------------------------
.PRECIOUS: %.elf
%.3gx: %.elf
#---------------------------------------------------------------------------------
	@echo creating $(notdir $@)
	@3gxtool -s $(word 1, $^) $(TOPDIR)/$(PLGINFO) $@

-include $(DEPENDS)

#---------------------------------------------------------------------------------
endif
