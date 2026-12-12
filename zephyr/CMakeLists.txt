if(CONFIG_TOTEM_REGOUT0_3V3 OR CONFIG_TOTEM_QSPI_OFF OR CONFIG_TOTEM_USB_BATTERY_HID)
  zephyr_library()
endif()

if(CONFIG_TOTEM_REGOUT0_3V3)
  zephyr_library_sources(src/regout0.c)
endif()

if(CONFIG_TOTEM_QSPI_OFF)
  zephyr_library_sources(src/qspi_off.c)
endif()

if(CONFIG_TOTEM_USB_BATTERY_HID)
  zephyr_library_sources(src/usb_battery_hid.c)
  zephyr_library_include_directories(${APPLICATION_SOURCE_DIR}/include)
endif()
