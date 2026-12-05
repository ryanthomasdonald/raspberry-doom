################################################################################
#
# rdoom-display-test
#
################################################################################

RDOOM_DISPLAY_TEST_VERSION = 0.1
RDOOM_DISPLAY_TEST_SITE = $(BR2_EXTERNAL_RASPBERRY_DOOM_PATH)/../src
RDOOM_DISPLAY_TEST_SITE_METHOD = local
RDOOM_DISPLAY_TEST_LICENSE = GPL-2.0+
RDOOM_DISPLAY_TEST_LICENSE_FILES = COPYING
RDOOM_DISPLAY_TEST_DEPENDENCIES = libdrm host-pkgconf

# 'clean' first: the local source dir may hold binaries built on the host.
define RDOOM_DISPLAY_TEST_BUILD_CMDS
	$(TARGET_MAKE_ENV) $(MAKE) -C $(@D) clean
	$(TARGET_MAKE_ENV) $(TARGET_CONFIGURE_OPTS) \
		PKG_CONFIG="$(PKG_CONFIG_HOST_BINARY)" \
		$(MAKE) -C $(@D) rdoom-display-test
endef

define RDOOM_DISPLAY_TEST_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/rdoom-display-test \
		$(TARGET_DIR)/usr/bin/rdoom-display-test
endef

$(eval $(generic-package))
