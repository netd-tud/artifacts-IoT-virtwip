PKG_NAME    = femto-container
PKG_VERSION = 05e4566312009af60fa76d35fcf15f1e9b6c5725
PKG_URL     = https://github.com/future-proof-iot/Femto-Container.git
PKG_LICENSE = apache

PKG_SOURCE_LOCAL = $(RIOTBASE)/../femto-container

include $(RIOTBASE)/pkg/pkg.mk

all:
	$(QQ)"$(MAKE)" -C $(PKG_SOURCE_DIR)/src -f $(PKG_DIR)/Makefile.femto MODULE=$(PKG_NAME)
