################################################################################
#
# libldac — Sony LDAC Bluetooth codec library (RFC-0003)
#
# Default (public base rootfs): upstream AOSP `platform/external/libldac`
# (Apache-2.0), encoder + ABR only (`libldacBT_enc.so.2`, `libldacBT_abr.so.2`,
# `ldacBT-enc.pc`, `ldacBT-abr.pc`).  No `ldacBT-dec.pc` is installed so
# BlueALSA builds without `HAVE_LDAC_DECODE`.
#
# Opt-in local/private builds (`BR2_PACKAGE_LIBLDAC_DECODER=y`): builds
# `open-vela/external_libldac` (combined encoder + decoder + ABR) and installs
# `ldacBT-dec.pc`.
#
################################################################################

ifeq ($(BR2_PACKAGE_LIBLDAC_DECODER),y)
LIBLDAC_VERSION = 6e0474c954103ff7aefb7908b97e65522c9208fa
LIBLDAC_SITE = https://github.com/open-vela/external_libldac.git
LIBLDAC_SITE_METHOD = git
LIBLDAC_CORE_LIB = libldacBT
LIBLDAC_CORE_VER = 2.0.72
LIBLDAC_CORE_LINK = -lldacBT
else
LIBLDAC_VERSION = eeee1a3f5f8df1282e3a6d297085885fd886737b
LIBLDAC_SITE = https://android.googlesource.com/platform/external/libldac
LIBLDAC_SITE_METHOD = git
LIBLDAC_CORE_LIB = libldacBT_enc
LIBLDAC_CORE_VER = 2.0.2.3
LIBLDAC_CORE_LINK = -lldacBT_enc
endif

LIBLDAC_LICENSE = Apache-2.0
LIBLDAC_LICENSE_FILES = LICENSE NOTICE
LIBLDAC_INSTALL_STAGING = YES

LIBLDAC_CFLAGS = $(TARGET_CFLAGS) -O3 -fPIC -I$(@D)/inc -I$(@D)/src

define LIBLDAC_BUILD_CMDS
	$(TARGET_CC) $(LIBLDAC_CFLAGS) -c $(@D)/src/ldaclib.c -o $(@D)/ldaclib.o
	$(TARGET_CC) $(LIBLDAC_CFLAGS) -c $(@D)/src/ldacBT.c -o $(@D)/ldacBT.o
	$(TARGET_CC) $(TARGET_LDFLAGS) -shared -Wl,-soname,$(LIBLDAC_CORE_LIB).so.2 \
		-o $(@D)/$(LIBLDAC_CORE_LIB).so.$(LIBLDAC_CORE_VER) \
		$(@D)/ldacBT.o $(@D)/ldaclib.o -lm
	ln -sf $(LIBLDAC_CORE_LIB).so.$(LIBLDAC_CORE_VER) $(@D)/$(LIBLDAC_CORE_LIB).so.2
	ln -sf $(LIBLDAC_CORE_LIB).so.$(LIBLDAC_CORE_VER) $(@D)/$(LIBLDAC_CORE_LIB).so
	$(TARGET_CC) $(TARGET_CFLAGS) -O3 -fPIC -I$(@D)/abr/inc -I$(@D)/inc \
		-c $(@D)/abr/src/ldacBT_abr.c -o $(@D)/ldacBT_abr.o
	$(TARGET_CC) $(TARGET_LDFLAGS) -shared -Wl,-soname,libldacBT_abr.so.2 \
		-o $(@D)/libldacBT_abr.so.$(LIBLDAC_CORE_VER) $(@D)/ldacBT_abr.o \
		-L$(@D) $(LIBLDAC_CORE_LINK)
endef

ifeq ($(BR2_PACKAGE_LIBLDAC_DECODER),y)
define LIBLDAC_INSTALL_STAGING_DEC_PC
	$(INSTALL) -D -m 0644 $(LIBLDAC_PKGDIR)/ldacBT-dec.pc \
		$(STAGING_DIR)/usr/lib/pkgconfig/ldacBT-dec.pc
	rm -f $(STAGING_DIR)/usr/lib/libldacBT_enc.so*
endef
define LIBLDAC_CLEAN_TARGET_OTHER
	rm -f $(TARGET_DIR)/usr/lib/libldacBT_enc.so*
endef
else
define LIBLDAC_INSTALL_STAGING_DEC_PC
	rm -f $(STAGING_DIR)/usr/lib/pkgconfig/ldacBT-dec.pc \
		$(STAGING_DIR)/usr/lib/libldacBT.so*
endef
define LIBLDAC_CLEAN_TARGET_OTHER
	rm -f $(TARGET_DIR)/usr/lib/libldacBT.so*
endef
endif

define LIBLDAC_INSTALL_STAGING_CMDS
	$(INSTALL) -D -m 0644 $(@D)/inc/ldacBT.h \
		$(STAGING_DIR)/usr/include/ldacBT.h
	$(INSTALL) -D -m 0644 $(@D)/abr/inc/ldacBT_abr.h \
		$(STAGING_DIR)/usr/include/ldacBT_abr.h
	$(INSTALL) -D -m 0755 $(@D)/$(LIBLDAC_CORE_LIB).so.$(LIBLDAC_CORE_VER) \
		$(STAGING_DIR)/usr/lib/$(LIBLDAC_CORE_LIB).so.$(LIBLDAC_CORE_VER)
	ln -sf $(LIBLDAC_CORE_LIB).so.$(LIBLDAC_CORE_VER) $(STAGING_DIR)/usr/lib/$(LIBLDAC_CORE_LIB).so.2
	ln -sf $(LIBLDAC_CORE_LIB).so.$(LIBLDAC_CORE_VER) $(STAGING_DIR)/usr/lib/$(LIBLDAC_CORE_LIB).so
	rm -f $(STAGING_DIR)/usr/lib/libldacBT_abr.so*
	$(INSTALL) -D -m 0755 $(@D)/libldacBT_abr.so.$(LIBLDAC_CORE_VER) \
		$(STAGING_DIR)/usr/lib/libldacBT_abr.so.$(LIBLDAC_CORE_VER)
	ln -sf libldacBT_abr.so.$(LIBLDAC_CORE_VER) $(STAGING_DIR)/usr/lib/libldacBT_abr.so.2
	ln -sf libldacBT_abr.so.$(LIBLDAC_CORE_VER) $(STAGING_DIR)/usr/lib/libldacBT_abr.so
	sed -e 's|^Version:.*|Version: $(LIBLDAC_CORE_VER)|' \
		-e 's|-lldacBT|$(LIBLDAC_CORE_LINK)|' \
		$(LIBLDAC_PKGDIR)/ldacBT-enc.pc > $(@D)/ldacBT-enc.pc
	$(INSTALL) -D -m 0644 $(@D)/ldacBT-enc.pc \
		$(STAGING_DIR)/usr/lib/pkgconfig/ldacBT-enc.pc
	$(INSTALL) -D -m 0644 $(LIBLDAC_PKGDIR)/ldacBT-abr.pc \
		$(STAGING_DIR)/usr/lib/pkgconfig/ldacBT-abr.pc
	$(LIBLDAC_INSTALL_STAGING_DEC_PC)
endef

define LIBLDAC_INSTALL_TARGET_CMDS
	$(LIBLDAC_CLEAN_TARGET_OTHER)
	$(INSTALL) -D -m 0755 $(@D)/$(LIBLDAC_CORE_LIB).so.$(LIBLDAC_CORE_VER) \
		$(TARGET_DIR)/usr/lib/$(LIBLDAC_CORE_LIB).so.$(LIBLDAC_CORE_VER)
	ln -sf $(LIBLDAC_CORE_LIB).so.$(LIBLDAC_CORE_VER) $(TARGET_DIR)/usr/lib/$(LIBLDAC_CORE_LIB).so.2
	rm -f $(TARGET_DIR)/usr/lib/libldacBT_abr.so*
	$(INSTALL) -D -m 0755 $(@D)/libldacBT_abr.so.$(LIBLDAC_CORE_VER) \
		$(TARGET_DIR)/usr/lib/libldacBT_abr.so.$(LIBLDAC_CORE_VER)
	ln -sf libldacBT_abr.so.$(LIBLDAC_CORE_VER) $(TARGET_DIR)/usr/lib/libldacBT_abr.so.2
endef

$(eval $(generic-package))
