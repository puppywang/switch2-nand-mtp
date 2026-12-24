TARGET   := nand-mtp
BUILD    := build
PREFIX   := $(DEVKITPRO)/devkitA64/bin/aarch64-none-elf-
VERSION  := 1.0.0

include $(DEVKITPRO)/libounce/switch2_cpu.mk

ARCH     := $(SWITCH2_CPU) -mtp=soft -fPIE
COMMON   := -O2 -Wall -Wextra -Wno-unused-parameter -Wno-format-truncation \
            -ffunction-sections -fdata-sections -D__SWITCH__ -D__SWITCH2__ \
            -I$(DEVKITPRO)/libounce/include \
            -I$(DEVKITPRO)/portlibs/switch2/include \
            -I$(DEVKITPRO)/portlibs/switch/include \
            -I$(DEVKITPRO)/portlibs/switch/include/freetype2 \
            -Ivendor/libhaze/include \
            -Isource

CFLAGS   := $(ARCH) -std=gnu11 $(COMMON)
CXXFLAGS := $(ARCH) -std=gnu++23 $(COMMON) -Wno-tautological-compare
LDFLAGS  := $(ARCH) -specs=$(DEVKITPRO)/libounce/switch.specs -Wl,--gc-sections,-Map,$(BUILD)/$(TARGET).map

LIBS     := -L$(DEVKITPRO)/portlibs/switch2/lib -L$(DEVKITPRO)/libounce/lib -L$(DEVKITPRO)/portlibs/switch/lib \
            -Wl,--start-group -lzstd -lharfbuzz -lfreetype -lbz2 -lpng16 -lz -lnx -lstdc++ -lpthread -lm -Wl,--end-group

APP_CPP  := main bis_engine vendor_nand nand_mtp_fs
APP_C    := ui_ft
HAZE_CPP := async_usb_server device_properties event_reactor haze ptp_object_database ptp_object_heap \
            ptp_responder_mtp_operations ptp_responder_ptp_operations ptp_responder usb_session \
            threaded_file_transfer log

OBJS := $(addprefix $(BUILD)/,$(addsuffix .o,$(APP_CPP))) \
        $(addprefix $(BUILD)/,$(addsuffix .o,$(APP_C))) \
        $(addprefix $(BUILD)/haze_,$(addsuffix .o,$(HAZE_CPP)))

HEADERS := $(wildcard source/*.h) $(wildcard vendor/libhaze/include/*.h) $(wildcard vendor/libhaze/include/haze/*.hpp)

.PHONY: all clean
all: $(TARGET).nro

$(BUILD):
	@mkdir -p $@

$(BUILD)/%.o: source/%.cpp $(HEADERS) | $(BUILD)
	$(PREFIX)g++ $(CXXFLAGS) -c $< -o $@

$(BUILD)/%.o: source/%.c $(HEADERS) | $(BUILD)
	$(PREFIX)gcc $(CFLAGS) -c $< -o $@

$(BUILD)/haze_%.o: vendor/libhaze/source/%.cpp $(HEADERS) | $(BUILD)
	$(PREFIX)g++ $(CXXFLAGS) -c $< -o $@

$(BUILD)/$(TARGET).elf: $(OBJS)
	$(PREFIX)g++ $(LDFLAGS) $^ $(LIBS) -o $@

$(BUILD)/$(TARGET).nacp: Makefile | $(BUILD)
	$(DEVKITPRO)/tools/bin/nacptool --create "NAND MTP" "puppywang" "$(VERSION)" $@

$(TARGET).nro: $(BUILD)/$(TARGET).elf $(BUILD)/$(TARGET).nacp icon.jpg
	$(DEVKITPRO)/tools/bin/elf2nro $< $@ --icon=icon.jpg --nacp=$(BUILD)/$(TARGET).nacp

clean:
	rm -rf $(BUILD) $(TARGET).nro
