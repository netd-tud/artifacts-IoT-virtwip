PKG_NAME    = femto-container
PKG_VERSION = fdc23946a6039bb1b7d6a442b20adcdb69d3c967
PKG_URL     = https://github.com/future-proof-iot/Femto-Container.git
PKG_LICENSE = apache

PKG_SOURCE_LOCAL = $(RIOTBASE)/../external/femto-containers-src

include $(RIOTBASE)/pkg/pkg.mk

all:
	$(QQ)"$(MAKE)" -C $(PKG_SOURCE_DIR)/src -f $(PKG_DIR)/Makefile.femto MODULE=$(PKG_NAME)
