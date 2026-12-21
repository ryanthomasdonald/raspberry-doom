################################################################################
#
# rdoom-loader
#
################################################################################

RDOOM_LOADER_VERSION = 0.1
RDOOM_LOADER_SITE = $(BR2_EXTERNAL_RASPBERRY_DOOM_PATH)/../src
RDOOM_LOADER_SITE_METHOD = local
RDOOM_LOADER_LICENSE = GPL-2.0+
RDOOM_LOADER_LICENSE_FILES = COPYING
RDOOM_LOADER_DEPENDENCIES = libdrm alsa-lib host-pkgconf

# 'clean' first: the local source dir may hold binaries built on the host.
define RDOOM_LOADER_BUILD_CMDS
	$(TARGET_MAKE_ENV) $(MAKE) -C $(@D) clean
	$(TARGET_MAKE_ENV) $(TARGET_CONFIGURE_OPTS) \
		PKG_CONFIG="$(PKG_CONFIG_HOST_BINARY)" \
		$(MAKE) -C $(@D) rdoom-loader rdoom-datapart
endef

define RDOOM_LOADER_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/rdoom-loader $(TARGET_DIR)/usr/bin/rdoom-loader
	$(INSTALL) -D -m 0755 $(@D)/rdoom-datapart $(TARGET_DIR)/usr/sbin/rdoom-datapart
endef

$(eval $(generic-package))
