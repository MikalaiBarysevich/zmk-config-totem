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

if(CONFIG_TOTEM_SPLIT_SLEEP_NOTICE)
  target_sources(app PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/split_sleep.c)
  target_include_directories(app PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)

  # Apply the small pre-suspend hook to a build-local copy of ZMK v0.3.0.
  # West's checkout remains untouched, including in simultaneous builds.
  find_package(Git REQUIRED)
  set(activity_source "${APPLICATION_SOURCE_DIR}/src/activity.c")
  set(activity_patch "${CMAKE_CURRENT_SOURCE_DIR}/split-sleep-activity.patch")
  set(activity_dir "${CMAKE_CURRENT_BINARY_DIR}/totem-sleep")
  file(MAKE_DIRECTORY "${activity_dir}")
  configure_file("${activity_source}" "${activity_dir}/activity.c" COPYONLY)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${activity_patch}")
  execute_process(
    COMMAND "${GIT_EXECUTABLE}" apply --no-index "${activity_patch}"
    WORKING_DIRECTORY "${activity_dir}"
    RESULT_VARIABLE activity_patch_result
  )
  if(NOT activity_patch_result STREQUAL "0")
    message(FATAL_ERROR "TOTEM sleep hook could not patch ZMK's activity.c")
  endif()
  set_source_files_properties("${activity_source}" TARGET_DIRECTORY app
    PROPERTIES HEADER_FILE_ONLY TRUE)
  target_sources(app PRIVATE "${activity_dir}/activity.c")
endif()
