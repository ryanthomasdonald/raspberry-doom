################################################################################
#
# rdoom-pi4-firmware
#
# The rpi-firmware package pins a GPU firmware from December 2025, but our
# kernel is a November 2026 rpi-6.12.y snapshot; Raspberry Pi ships the two
# as a matched pair. With the old firmware the Pi 4's headphone jack stayed
# silent: the firmware accepted audio from snd-bcm2835 far faster than real
# time and played nothing. This installs the firmware from late November
# 2026 (raspberrypi/firmware 46c2fa4, 2026-11-25) instead.
#
################################################################################

RDOOM_PI4_FIRMWARE_VERSION = 46c2fa49622d28b4d48f2c536f9693831b824f8f
RDOOM_PI4_FIRMWARE_SITE = https://raw.githubusercontent.com/raspberrypi/firmware/$(RDOOM_PI4_FIRMWARE_VERSION)/boot
RDOOM_PI4_FIRMWARE_SOURCE = start4.elf
RDOOM_PI4_FIRMWARE_EXTRA_DOWNLOADS = fixup4.dat LICENCE.broadcom
RDOOM_PI4_FIRMWARE_LICENSE = BSD-3-Clause
RDOOM_PI4_FIRMWARE_LICENSE_FILES = LICENCE.broadcom
RDOOM_PI4_FIRMWARE_INSTALL_TARGET = NO
RDOOM_PI4_FIRMWARE_INSTALL_IMAGES = YES
# Install after rpi-firmware, so these files replace its copies.
RDOOM_PI4_FIRMWARE_DEPENDENCIES = rpi-firmware

define RDOOM_PI4_FIRMWARE_EXTRACT_CMDS
	cp $(RDOOM_PI4_FIRMWARE_DL_DIR)/start4.elf \
		$(RDOOM_PI4_FIRMWARE_DL_DIR)/fixup4.dat \
		$(RDOOM_PI4_FIRMWARE_DL_DIR)/LICENCE.broadcom $(@D)/
endef

define RDOOM_PI4_FIRMWARE_INSTALL_IMAGES_CMDS
	$(INSTALL) -D -m 0644 $(@D)/start4.elf $(BINARIES_DIR)/rpi-firmware/start4.elf
	$(INSTALL) -D -m 0644 $(@D)/fixup4.dat $(BINARIES_DIR)/rpi-firmware/fixup4.dat
endef

$(eval $(generic-package))
