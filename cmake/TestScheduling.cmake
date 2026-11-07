# Each test already owns its temporary fixtures. Libraries such as Ultralytics
# also write user configuration during import, so give every test its own path.
get_property(apollo_tests DIRECTORY PROPERTY TESTS)
foreach(test IN LISTS apollo_tests)
  set(settings "${CMAKE_CURRENT_BINARY_DIR}/test-settings/${test}")
  file(MAKE_DIRECTORY "${settings}")
  set_property(TEST "${test}" APPEND PROPERTY ENVIRONMENT
    "YOLO_CONFIG_DIR=${settings}" "YOLO_OFFLINE=true" "YOLO_AUTOINSTALL=false"
    "OMP_NUM_THREADS=1" "MKL_NUM_THREADS=1" "OPENBLAS_NUM_THREADS=1")
endforeach()

# These fixtures already use Qt's offscreen plugin and unique temporary
# settings/worker directories. They never compete for Windows focus or layout.
# Keep their platform explicit so they can overlap the native-desktop group.
foreach(test IN ITEMS cv_window network_timing dataset_studio training_panel)
  if(TEST "${test}")
    set_property(TEST "${test}" APPEND PROPERTY ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  endif()
endforeach()

# Qt window/focus/layout tests share the desktop. Serialize that group, while
# independent protocol, file, worker and Python tests can use the other slots.
# Keep the desktop_layout fixture in CMakeLists: its restart still requires a
# successful smoke test, even when CTest chooses a different execution order.
foreach(test IN ITEMS
    app_startup_updates account_dialog model_library resource_library
    swing_controls fishing_controls
    titan_slot_window workspace_layout workspace_layout_native
    desktop_smoke layout_restart internal_tools_boundary)
  if(TEST "${test}")
    set_property(TEST "${test}" APPEND PROPERTY RESOURCE_LOCK desktop_display)
  endif()
endforeach()
