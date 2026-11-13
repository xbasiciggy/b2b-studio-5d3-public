MODEL = 70D
FW_VERSION = 112

TOP_DIR = ../..

AUTOEXEC_BASE = 0x800000
FIR_BASE = 0x800120

#CANON_FIR = 70D00112.FIR
MAIN_FIRMWARE_ADDR = 0xFF0C0000
PLATFORM_ARCH = armv5te

ML_SRC_EXTRA_OBJS = $(BUILD_DIR)/afma.o $(BUILD_DIR)/reloc.o

#we keep rec indicators enabled but
#bitrate stuff is disabled in features.h
ML_BITRATE_OBJ = bitrate-5d3.o

# Load ML at the beginning of the AllocateMemory pool
# default 0x44C000 - 0xD3C000, patched to 0x4E0000 - 0xD3C000 (592K for us).
RESTARTSTART = 0x44C100
ML_BOOT_OBJ = boot-d45-am.o
ML_SRC_EXTRA_OBJS += $(BUILD_DIR)/filmroll.o $(BUILD_DIR)/fos_gfx.o $(BUILD_DIR)/fos_film.o $(BUILD_DIR)/fos_ui.o $(BUILD_DIR)/fos_shelf.o $(BUILD_DIR)/fos_pages.o $(BUILD_DIR)/fos_hud.o $(BUILD_DIR)/fos_bake.o $(BUILD_DIR)/fos_studio.o $(BUILD_DIR)/fos_preview.o $(BUILD_DIR)/fos_quick.o $(BUILD_DIR)/tjpgd.o $(BUILD_DIR)/fos_nodark.o $(BUILD_DIR)/fos_jpeg.o $(BUILD_DIR)/fos_bench.o

include ../Makefile
.DEFAULT_GOAL := $(BUILD_DIR)/cam_complete
