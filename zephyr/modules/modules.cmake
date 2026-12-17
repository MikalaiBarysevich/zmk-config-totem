# Backport https://github.com/zmkfirmware/zmk/pull/3070 to ZMK v0.3.0.
# This module hook runs before Kconfig. A .conf cannot undo a Kconfig select.
if(SHIELD STREQUAL "totem_dongle")
  set(zmk_kconfig "${APPLICATION_SOURCE_DIR}/Kconfig")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${zmk_kconfig}")
  file(READ "${zmk_kconfig}" contents)
  string(REPLACE "    select USB_HID_BOOT_PROTOCOL\n    select USB_DEVICE_SOF\n"
                 "    select USB_HID_BOOT_PROTOCOL\n" contents "${contents}")

  # Resolve ZMK's relative includes from the original directory, not the build tree.
  string(REPLACE "rsource \"" "source \"${APPLICATION_SOURCE_DIR}/" contents "${contents}")
  set(KCONFIG_ROOT "${CMAKE_CURRENT_BINARY_DIR}/Kconfig.totem")
  file(WRITE "${KCONFIG_ROOT}" "${contents}")
endif()
