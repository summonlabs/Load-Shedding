# One program per subject of the README. Each runs in a folder of its own, and every case makes
# its files in a folder nobody else uses (scratch.hpp).
find_package(Threads REQUIRED)
get_target_property(library_type load_shedding TYPE)
if(WIN32 AND library_type STREQUAL "SHARED_LIBRARY")
  # Windows looks for the library beside the program.
  add_custom_target(load_shedding_beside_contract
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/$<$<BOOL:${CMAKE_CONFIGURATION_TYPES}>:$<CONFIG>>"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:load_shedding>"
      "${CMAKE_CURRENT_BINARY_DIR}/$<$<BOOL:${CMAKE_CONFIGURATION_TYPES}>:$<CONFIG>>"
    DEPENDS load_shedding)
endif()
foreach(subject IN ITEMS store recovery files paths layout values json policy facility
                         selection accounting ordering restoration effects authority precedence
                         idempotency history state concurrency model tool process examples report)
  set(contract_target test_contract_${subject})
  if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${contract_target}.cpp")
    continue()
  endif()
  if(subject MATCHES "^(tool|process)$" AND NOT TARGET load_shedding_cli)
    continue()
  endif()
  if(subject STREQUAL "examples" AND NOT TARGET example_lifecycle)
    continue()
  endif()
  if(subject STREQUAL "report" AND NOT TARGET bench_plan)
    continue()
  endif()
  add_executable(${contract_target} ${contract_target}.cpp end_children.cpp)
  target_link_libraries(${contract_target} PRIVATE load_shedding_test_support Threads::Threads)
  target_include_directories(${contract_target} PRIVATE "${PROJECT_SOURCE_DIR}/src" "${PROJECT_SOURCE_DIR}/tests")
  load_shedding_apply_strict_options(${contract_target})
  foreach(program IN ITEMS load_shedding_cli load_shedding_test_helper bench_plan example_lifecycle
                           example_protected_and_unknown example_stale_authority
                           example_persistence_recovery)
    if(TARGET ${program})
      string(REGEX REPLACE "^load_shedding_" "" program_name "${program}")
      string(TOUPPER "${program_name}" program_name)
      target_compile_definitions(${contract_target} PRIVATE
        "PROGRAM_${program_name}=\"$<TARGET_FILE:${program}>\"")
      add_dependencies(${contract_target} ${program})
    endif()
  endforeach()
  if(TARGET load_shedding_beside_contract)
    add_dependencies(${contract_target} load_shedding_beside_contract)
  endif()
  file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/run/${subject}")
  add_test(NAME ${contract_target} COMMAND ${contract_target}
           WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/run/${subject}")
endforeach()
