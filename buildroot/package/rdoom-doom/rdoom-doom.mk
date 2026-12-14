################################################################################
#
# rdoom-doom
#
################################################################################

RDOOM_DOOM_VERSION = 0.1
RDOOM_DOOM_SITE = $(BR2_EXTERNAL_RASPBERRY_DOOM_PATH)/../DOOM/linuxdoom-1.10
RDOOM_DOOM_SITE_METHOD = local
RDOOM_DOOM_LICENSE = GPL-2.0
RDOOM_DOOM_LICENSE_FILES = LICENSE.TXT
RDOOM_DOOM_DEPENDENCIES = libdrm alsa-lib fluidsynth zlib opusfile host-pkgconf

# The engine, its licence and the platform layer live in different
# directories of the repository; bring them into the build directory.
define RDOOM_DOOM_COPY_PLATFORM
	rsync -a $(BR2_EXTERNAL_RASPBERRY_DOOM_PATH)/../src/platform/ $(@D)/platform/
	cp $(BR2_EXTERNAL_RASPBERRY_DOOM_PATH)/../DOOM/LICENSE.TXT $(@D)/LICENSE.TXT
endef
RDOOM_DOOM_POST_RSYNC_HOOKS += RDOOM_DOOM_COPY_PLATFORM

# 'clean' first: the local source dir may hold objects built on the host.
define RDOOM_DOOM_BUILD_CMDS
	$(TARGET_MAKE_ENV) $(MAKE) -C $(@D) clean
	$(TARGET_MAKE_ENV) $(TARGET_CONFIGURE_OPTS) \
		PKG_CONFIG="$(PKG_CONFIG_HOST_BINARY)" \
		$(MAKE) -C $(@D) VIDEO=drm PLATFORM_DIR=$(@D)/platform
endef

define RDOOM_DOOM_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/build-drm/rdoom $(TARGET_DIR)/usr/games/rdoom
endef

$(eval $(generic-package))
