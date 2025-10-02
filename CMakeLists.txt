cmake_minimum_required(VERSION 3.15)

# Project
project(async_multidevice C)

# Let the user choose build type if using single-config generators (Ninja/Makefiles)
if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# Find OpenCL (uses system ICD loader)
find_package(OpenCL REQUIRED)

# Sources
set(SRC
  main.c
)

add_executable(${PROJECT_NAME} ${SRC})

# C standard and warnings
set_property(TARGET ${PROJECT_NAME} PROPERTY C_STANDARD 11)
if(MSVC)
  # Use conforming preprocessor to avoid C5105 noise from Windows SDK headers
  target_compile_options(${PROJECT_NAME} PRIVATE /O2 /W3 /Zc:preprocessor /wd5105)
  target_compile_definitions(${PROJECT_NAME} PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
  target_compile_options(${PROJECT_NAME} PRIVATE -O2 -Wall -Wextra)
endif()

# OpenCL include + link
target_link_libraries(${PROJECT_NAME} PRIVATE OpenCL::OpenCL)

# Use OpenCL 3.0 headers (silences defaulting message)
target_compile_definitions(${PROJECT_NAME} PRIVATE CL_TARGET_OPENCL_VERSION=300)

# Copy kernel (and plot script if present) next to the built exe for easy running
set(RUNTIME_DIR $<TARGET_FILE_DIR:${PROJECT_NAME}>)
foreach(f vector_add_kernel.cl plot.gp)
  if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/${f})
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
              ${CMAKE_CURRENT_SOURCE_DIR}/${f} ${RUNTIME_DIR})
  endif()
endforeach()

# Nice output message after build
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E echo "Built: $<TARGET_FILE:${PROJECT_NAME}>"
  COMMAND ${CMAKE_COMMAND} -E echo "Kernel copied to: ${RUNTIME_DIR}"
)
