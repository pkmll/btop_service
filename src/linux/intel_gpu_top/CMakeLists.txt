# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 btop_service contributors
# Modified 2026 for btop_service: attach Intel GPU objects to btop_core.

add_library(igt OBJECT
  igt_perf.c
  intel_device_info.c
  intel_gpu_top.c
  intel_name_lookup_shim.c
)

if(BTOP_LTO)
  # We have checked LTO support already and it's supported :)
  set_target_properties(igt PROPERTIES INTERPROCEDURAL_OPTIMIZATION ON)
endif()

# Disable all warnings
target_compile_options(igt PRIVATE -w)

# Add igt objects to the btop core library
target_sources(btop_core PRIVATE $<TARGET_OBJECTS:igt>)
