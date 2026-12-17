function(totem_patch_source source_root relative_path patch_file target)
  find_package(Git REQUIRED)
  set(source "${source_root}/${relative_path}")
  set(patch "${CMAKE_CURRENT_SOURCE_DIR}/${patch_file}")
  set(patched_dir "${CMAKE_CURRENT_BINARY_DIR}/patched")

  # Apply the patch to a build-local copy, leaving the west checkout untouched.
  configure_file("${source}" "${patched_dir}/${relative_path}" COPYONLY)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${patch}")
  execute_process(
    COMMAND "${GIT_EXECUTABLE}" apply --no-index "${patch}"
    WORKING_DIRECTORY "${patched_dir}"
    RESULT_VARIABLE patch_result
  )
  if(NOT patch_result STREQUAL "0")
    message(FATAL_ERROR "TOTEM could not apply ${patch_file} to ${source}")
  endif()

  set_source_files_properties("${source}" TARGET_DIRECTORY "${target}"
    PROPERTIES HEADER_FILE_ONLY TRUE)
  target_sources("${target}" PRIVATE "${patched_dir}/${relative_path}")
endfunction()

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

if(CONFIG_ZMK_SPLIT_BLE AND CONFIG_ZMK_SPLIT_ROLE_CENTRAL)
  # ZMK #3538 by Tadashi Kadowaki (MIT):
  # Drop this once the pinned ZMK includes the upstream fix.
  totem_patch_source("${APPLICATION_SOURCE_DIR}" src/split/bluetooth/central.c
    split-scan-retry.patch app)
endif()

if(CONFIG_TOTEM_SPLIT_SLEEP_NOTICE)
  target_sources(app PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/split_sleep.c)
  target_include_directories(app PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)

  totem_patch_source("${APPLICATION_SOURCE_DIR}/src" activity.c
    split-sleep-activity.patch app)
endif()
