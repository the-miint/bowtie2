# API tests — compile as C to verify C compatibility of bt2_api.h

# The tests check with assert(). Every build type CI uses defines NDEBUG (Release
# in the top-level CMakeLists.txt, RelWithDebInfo through CMake's default flags),
# which compiles those checks out. Undefine it for the targets in this directory;
# the libraries they link keep their own flags.
add_compile_options(-UNDEBUG)

# The libraries these tests link have the test hooks (bt2_test_hooks.h); so
# must every test, which compiles bowtie2's headers' inline code itself: the
# same inline code compiled with the hooks and without them in one program
# is two definitions of it.
add_compile_definitions(BT2_TEST_HOOKS)

# Helper macro for C API test executables
macro(add_api_test name)
  add_executable(${name} ${name}.c)
  target_link_libraries(${name} bowtie2-align-s-lib)
  set_target_properties(${name} PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON)
  add_test(NAME api-${name}
    COMMAND ${name}
    WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})
  # A test that cannot run here exits 77 (TEST_SKIP in test_helpers.h)
  set_tests_properties(api-${name} PROPERTIES SKIP_RETURN_CODE 77)
endmacro()

# Phase 0 tests
add_api_test(test_header)
add_api_test(test_link)
add_api_test(test_config_init)

# Phase 1 tests
add_api_test(test_align_basic)
add_api_test(test_align_paired)
add_api_test(test_context_reuse)
add_api_test(test_error_invalid_index)
add_api_test(test_error_null)

# api_dump helper (used by Python comparison tests)
add_executable(api_dump api_dump.c)
target_link_libraries(api_dump bowtie2-align-s-lib)
set_target_properties(api_dump PROPERTIES
  C_STANDARD 11
  C_STANDARD_REQUIRED ON)

# Phase 3 tests — in-memory input
add_api_test(test_input_memory)
add_api_test(test_input_paired_memory)
add_api_test(test_input_empty)
add_api_test(test_input_no_qual)

# v0.3 optional-tag fields (YS/XN/XM/XO/XG)
add_api_test(test_align_tag_fields)

# api_dump_memory helper (used by Python memory-vs-file comparison tests)
add_executable(api_dump_memory api_dump_memory.c)
target_link_libraries(api_dump_memory bowtie2-align-s-lib)
set_target_properties(api_dump_memory PROPERTIES
  C_STANDARD 11
  C_STANDARD_REQUIRED ON)

# Phase 4 tests — direct driver path (no temp files)
add_api_test(test_direct_no_tempfile)

# v0.4 — verify the --mm (memory_mapped) path does not leak index mappings
# across repeated runs on one context (munmap-on-teardown fix).
add_api_test(test_mm_no_vma_leak)

# Repeated runs on one context leave no file descriptor open.
add_api_test(test_fd_no_leak)

# Phase 5 tests — error handling and log callback
add_api_test(test_error_no_exit)
add_api_test(test_error_recovery)
add_api_test(test_log_callback)
add_api_test(test_error_invalid_mp)

# At nthreads=1 the aligner runs on the calling thread, starting no thread
add_api_test(test_align_inline)
# An input error the read parser throws comes back as an error return, at
# one thread and at two
add_api_test(test_error_read_parse)

# OutFileBuf reports a failed write, with and without its writer thread (a
# C++ unit test). A buffer the writer does not hand back makes close() wait
# forever, so the test gets a short timeout.
add_executable(test_outfilebuf_write_error test_outfilebuf_write_error.cpp)
target_link_libraries(test_outfilebuf_write_error bowtie2-align-s-lib)
# Where it writes its one file
target_compile_definitions(test_outfilebuf_write_error PRIVATE
  TEST_SCRATCH_DIR="${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME api-test_outfilebuf_write_error
  COMMAND test_outfilebuf_write_error
  WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})
set_tests_properties(api-test_outfilebuf_write_error PROPERTIES
  SKIP_RETURN_CODE 77
  TIMEOUT 120)

# OutFileBuf starts its writer once its file is open; a constructor that
# throws leaves no thread or descriptor behind (a C++ unit test)
add_executable(test_outfilebuf_start test_outfilebuf_start.cpp)
target_link_libraries(test_outfilebuf_start bowtie2-align-s-lib)
target_compile_definitions(test_outfilebuf_start PRIVATE
  TEST_SCRATCH_DIR="${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME api-test_outfilebuf_start
  COMMAND test_outfilebuf_start
  WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})
set_tests_properties(api-test_outfilebuf_start PROPERTIES
  SKIP_RETURN_CODE 77
  TIMEOUT 120)
# Phase 6 tests — index builder API (link against build library)
macro(add_build_api_test name)
  add_executable(${name} ${name}.c)
  target_link_libraries(${name} bowtie2-build-s-lib)
  set_target_properties(${name} PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON)
  add_test(NAME api-${name}
    COMMAND ${name}
    WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})
  # A test that cannot run here exits 77 (TEST_SKIP in test_helpers.h)
  set_tests_properties(api-${name} PROPERTIES SKIP_RETURN_CODE 77)
endmacro()

add_build_api_test(test_build_header)
add_build_api_test(test_build_config_init)
add_build_api_test(test_build_basic)
add_build_api_test(test_build_error)
add_build_api_test(test_build_context_reuse)
add_build_api_test(test_build_log_callback)
add_build_api_test(test_build_no_stdout)
# An empty reference file is skipped, and what read it freed
add_build_api_test(test_build_empty_reference)
target_compile_definitions(test_build_empty_reference PRIVATE
  TEST_SCRATCH_DIR="${CMAKE_CURRENT_BINARY_DIR}")
# A failed suffix-array block fails a build at more than one thread, with
# no thread of it left running
add_build_api_test(test_build_block_failure)
target_compile_definitions(test_build_block_failure PRIVATE
  TEST_SCRATCH_DIR="${CMAKE_CURRENT_BINARY_DIR}")
set_tests_properties(api-test_build_block_failure PROPERTIES TIMEOUT 300)

# Phase 7 integration test — links combined lib (aligner + builder)
add_executable(test_build_then_align test_build_then_align.c)
target_link_libraries(test_build_then_align bowtie2-combined-s-lib)
set_target_properties(test_build_then_align PROPERTIES
  C_STANDARD 11
  C_STANDARD_REQUIRED ON)
add_test(NAME api-test_build_then_align
  COMMAND test_build_then_align
  WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

# The aligner's and the builder's create check nthreads (combined lib)
add_executable(test_nthreads_config test_nthreads_config.c)
target_link_libraries(test_nthreads_config bowtie2-combined-s-lib)
set_target_properties(test_nthreads_config PROPERTIES
  C_STANDARD 11
  C_STANDARD_REQUIRED ON)
add_test(NAME api-test_nthreads_config
  COMMAND test_nthreads_config
  WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

# A thread that cannot start fails the run, naming it, with no thread of the
# run left behind (combined lib: alignment and the index builder's pool)
add_executable(test_thread_start_failure test_thread_start_failure.c)
target_link_libraries(test_thread_start_failure bowtie2-combined-s-lib)
set_target_properties(test_thread_start_failure PROPERTIES
  C_STANDARD 11
  C_STANDARD_REQUIRED ON)
target_compile_definitions(test_thread_start_failure PRIVATE
  TEST_SCRATCH_DIR="${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME api-test_thread_start_failure
  COMMAND test_thread_start_failure
  WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})
set_tests_properties(api-test_thread_start_failure PROPERTIES
  SKIP_RETURN_CODE 77
  TIMEOUT 300)
# A run returns once its alignment workers have ended
add_api_test(test_align_joins_workers)
# Reproducer for GPL-boundary macOS aarch64 SIGSEGV with all-N + no_unal
add_executable(test_repro_no_unal_all_n test_repro_no_unal_all_n.c)
target_link_libraries(test_repro_no_unal_all_n bowtie2-combined-s-lib)
set_target_properties(test_repro_no_unal_all_n PROPERTIES
  C_STANDARD 11
  C_STANDARD_REQUIRED ON)
add_test(NAME api-test_repro_no_unal_all_n
  COMMAND test_repro_no_unal_all_n
  WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

# bench_api helper (used by performance benchmark)
add_executable(bench_api bench_api.c)
target_link_libraries(bench_api bowtie2-align-s-lib)
set_target_properties(bench_api PROPERTIES
  C_STANDARD 11
  C_STANDARD_REQUIRED ON)

# api_build helper (used by Python build comparison test)
add_executable(api_build api_build.c)
target_link_libraries(api_build bowtie2-build-s-lib)
set_target_properties(api_build PROPERTIES
  C_STANDARD 11
  C_STANDARD_REQUIRED ON)

# Python correctness comparison tests
find_package(Python3 COMPONENTS Interpreter QUIET)
if (Python3_FOUND)
  add_test(NAME api-test-align-vs-native
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_align_vs_native.py
    WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})
  set_tests_properties(api-test-align-vs-native PROPERTIES
    DEPENDS "api-test_align_basic")

  add_test(NAME api-test-input-memory-vs-file
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_input_memory_vs_file.py
    WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})
  set_tests_properties(api-test-input-memory-vs-file PROPERTIES
    DEPENDS "api-test_input_memory")

  add_test(NAME api-test-build-vs-native
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_build_vs_native.py
    WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})
  set_tests_properties(api-test-build-vs-native PROPERTIES
    DEPENDS "api-test_build_basic")

  add_test(NAME api-test-options-vs-native
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_options_vs_native.py
    WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})
  set_tests_properties(api-test-options-vs-native PROPERTIES
    DEPENDS "api-test_align_basic"
    TIMEOUT 1800)
endif()
