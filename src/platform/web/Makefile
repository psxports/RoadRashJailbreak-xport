PROJECT_ROOT := $(abspath ../../..)
SHORT_NAME := RRJ
FULL_NAME := Road Rash: Jailbreak
CONFIG ?= Release
APP_SOURCES := $(wildcard $(PROJECT_ROOT)/src/*.c)
APP_DEFINES := -DWND_TITLE='"Road Rash: Jailbreak (xport)"' -DWND_WIDTH=960 -DWND_HEIGHT=720 -DFIELD_RATE=60 -DXPORT_ASSERT_ALWAYS=1

WEB_EXCLUDE_FILES += DATA/RRJ_RESIDENT.BIN DATA/SLUS_010.53 DATA/RASHCDF.BIN DATA/RASHCDG.BIN DATA/RASHCDI.BIN DATA/RASHCDR.BIN tools/duckstation/data/user/bios/scph5502.bin
WEB_EXCLUDE_FILES += RRJ_RESIDENT.BIN SLUS_010.53 RASHCDF.BIN RASHCDG.BIN RASHCDI.BIN RASHCDR.BIN
WEB_EXCLUDE_FILES += DATA/ALBUM.ALB DATA/ALBUM2.ALB DATA/ZZZDUMMY.FIL

# These STR resources contain menu image groups read by the native image loader
WEB_PACKAGER_FLAGS += --include-str DATA/FE/LEGAL.STR --include-str DATA/FE/BGRND2.STR --include-str DATA/FE/BGRND3.STR --include-str DATA/FE/CNTRLLR.STR --include-str DATA/FE/MISCRES.STR --include-str DATA/FE/TITLES.STR --include-str DATA/FE/TTL_CON2.STR --include-str DATA/FE/ALIAS.STR --include-str DATA/FE/MODES.STR --include-str DATA/FE/BIKES.STR --include-str DATA/FE/SSCOURSE.STR --include-str DATA/FE/FSCOURSE.STR --include-str DATA/FE/FIVEO.STR --include-str DATA/FE/BUST.STR --include-str DATA/FE/LOSE.STR --include-str DATA/FE/WIN.STR --include-str DATA/FE/WRECK.STR --include-str DATA/FE/JAILED.STR --include-str DATA/FE/ESCAPE.STR --include-str DATA/FE/DES_WIN.STR --include-str DATA/FE/KAF_WIN.STR --include-str DATA/FE/DES_LOSE.STR --include-str DATA/FE/KAF_LOSE.STR

include ../../../../xport/src/platform/web/Makefile

WEB_PACKAGER := $(PROJECT_ROOT)/tools/rrj_web_packager.py
