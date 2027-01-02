# Tests of tld_cloud.h. Programs are built from ./tld_cloud.h and ./tld.h with the flags of
# everything else in this build; tests/cloud/run.sh drives them against
# tests/cloud/mock_anthropic.py. No test ever contacts a provider, and none uses a real key.

# which code may know a provider; needs no libcurl
add_test(NAME cloud-layers COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/cloud/layers.sh ${CMAKE_SOURCE_DIR})

if(NOT CURL_FOUND)
  return()
endif()

function(cloud_program name)
  add_executable(${name} ${ARGN})
  target_include_directories(${name} PRIVATE ${CMAKE_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR})
  set_target_properties(${name} PROPERTIES C_STANDARD 11 C_EXTENSIONS OFF)
  target_link_libraries(${name} PRIVATE m Threads::Threads CURL::libcurl)
endfunction()

cloud_program(cloud-test cloud/cloud.c)
# the same with small limits for a batch, to see what is split
cloud_program(cloud-test-small cloud/cloud.c)
target_compile_definitions(cloud-test-small PRIVATE AI__AN_BATCH_REQUESTS=3 AI__AN_BATCH_BYTES=3000)
cloud_program(cloud-example ${CMAKE_SOURCE_DIR}/examples/cloud.c)
cloud_program(cloud-example-batch ${CMAKE_SOURCE_DIR}/examples/batch.c)
cloud_program(oom-cloud oom/oom_cloud.c)
# by hand, with a real key and at a cost of cents; ctest runs it against the mock only (cloud-real-api-on-mock)
cloud_program(claude-real-api-test cloud/claude_real_api_test.c)

# two translation units: with the build's flags, run, and in strict ISO C with warnings as errors
cloud_program(single-header-cloud integration/single_cloud_impl.c integration/single_cloud_use.c)
add_test(NAME single-header-cloud COMMAND single-header-cloud)
set(CLOUD_INC "")
foreach(d ${CURL_INCLUDE_DIRS})
  list(APPEND CLOUD_INC -idirafter ${d})
endforeach()
add_test(NAME single-header-cloud-strict
  COMMAND ${CMAKE_C_COMPILER} -std=c11 -Wall -Wextra -pedantic -Werror -fsyntax-only
          -I${CMAKE_SOURCE_DIR} -I${CMAKE_CURRENT_SOURCE_DIR} ${CLOUD_INC}
          ${CMAKE_CURRENT_SOURCE_DIR}/integration/single_cloud_impl.c
          ${CMAKE_CURRENT_SOURCE_DIR}/integration/single_cloud_use.c)
add_test(NAME fuzz-compile-cloud
  COMMAND ${CMAKE_C_COMPILER} -std=gnu11 -D_GNU_SOURCE -Wall -Wextra -Werror -fsyntax-only
          -I${CMAKE_SOURCE_DIR} ${CLOUD_INC} ${CMAKE_CURRENT_SOURCE_DIR}/fuzz/fuzz_cloud.c)

# libcurl is not instrumented: MemorySanitizer would take every byte it writes for uninitialised
if(CMAKE_C_FLAGS MATCHES "-fsanitize=memory")
  message(STATUS "MemorySanitizer: the tests of tld_cloud.h are built and not run")
  return()
endif()

# prices, events, translators, errors and keys, without a server
add_test(NAME cloud-local COMMAND cloud-test)
set_tests_properties(cloud-local PROPERTIES TIMEOUT 300)
set(CLOUD_RUN sh ${CMAKE_CURRENT_SOURCE_DIR}/cloud/run.sh)
foreach(group mock cache secret tls example real-api-on-mock threads batch batch-crash batch-threads oom)
  add_test(NAME cloud-${group}
    COMMAND ${CLOUD_RUN} ${group} $<TARGET_FILE_DIR:cloud-test>
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
  set_tests_properties(cloud-${group} PROPERTIES TIMEOUT 300)
endforeach()

# ThreadSanitizer, as for ai-tsan
if(AI_HAVE_TSAN)
  cloud_program(cloud-test-tsan cloud/cloud.c)
  target_compile_options(cloud-test-tsan PRIVATE -fsanitize=thread -g -O1)
  target_link_options(cloud-test-tsan PRIVATE -fsanitize=thread)
  foreach(group threads batch-threads)
    string(REPLACE "threads" "tsan" name ${group})
    add_test(NAME cloud-${name}
      COMMAND ${CLOUD_RUN} ${group} $<TARGET_FILE_DIR:cloud-test> -tsan
      WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    set_tests_properties(cloud-${name} PROPERTIES TIMEOUT 300)
  endforeach()
endif()
