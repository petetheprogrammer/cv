option(APOLLO_INTERNAL_TOOLS "Dataset Studio and NetX for private Debug builds only" OFF)
if(APOLLO_INTERNAL_TOOLS AND NOT CMAKE_BUILD_TYPE STREQUAL "Debug")
  message(FATAL_ERROR "APOLLO_INTERNAL_TOOLS is forbidden outside Debug builds")
endif()
