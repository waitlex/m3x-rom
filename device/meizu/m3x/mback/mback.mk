# Microtrust TEEI + Goodix GF318M mBack support
# Kernel side lives in kernel/patches (kernel-318 branch). The user-space
# TEEI/Goodix blobs are packaged from vendor/meizu/m3x/proprietary via
# m3x-vendor.mk; here we build the small native HAL host daemon and install
# its init service into /system/etc/init.
PRODUCT_PACKAGES += \
    m3x_mbackd \
    m3x_mback.rc
