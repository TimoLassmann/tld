# tlddoc writes docs/tld.md, docs/tld_cloud.md and docs/tld_doc.md from the comments in
# tld.h, tld_cloud.h and tld_doc.h,
# docs/tld_card.md (the rules of tld.h on one page) from the top comment of tld.h, and the
# corpus block in tld_doc.h from docs/tld.md.
#   cmake --build build --target docs     regenerate the manuals and the corpus block
#   ctest -R docs-current                 fails while any of the five is out of date
#   ctest -R docs-unchanged               fails if a run that changes nothing writes a file
#   ctest -R doc-examples                 fails while a doc-comment example does not compile or run
find_package(Threads REQUIRED)

add_executable(tlddoc tlddoc.c)
set_target_properties(tlddoc PROPERTIES C_STANDARD 11 C_EXTENSIONS OFF)
target_link_libraries(tlddoc PRIVATE m Threads::Threads)

add_custom_target(docs
  COMMAND tlddoc ${CMAKE_SOURCE_DIR}
  DEPENDS tlddoc
  COMMENT "Regenerating docs/tld.md, docs/tld_card.md, docs/tld_cloud.md, docs/tld_doc.md and the corpus in tld_doc.h"
  VERBATIM)

add_test(NAME docs-current COMMAND tlddoc --check ${CMAKE_SOURCE_DIR})

# A docs run that changes nothing leaves every output (and its modification time) alone,
# and an edit replaces the outputs whole; run on a copy of the headers in the build tree.
add_test(NAME docs-unchanged
  COMMAND sh ${CMAKE_SOURCE_DIR}/tests/docs/unchanged.sh $<TARGET_FILE:tlddoc>
          ${CMAKE_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR}/docs-unchanged)

# Every code example in the doc comments compiles and runs against the current headers;
# the ai_ ones of tld.h against tests/ai/mock_ollama.py, a mock server (never a real Ollama).
# The build's C flags go along, so a sanitizer build runs the examples with sanitizers.
string(TOUPPER "${CMAKE_BUILD_TYPE}" TLDDOC_BT)
set(TLDDOC_EX_FLAGS "${CMAKE_C_FLAGS} ${CMAKE_C_FLAGS_${TLDDOC_BT}}")
if(CMAKE_BUILD_TYPE MATCHES ASAN)       # its -fsanitize=address is a compile option
  string(APPEND TLDDOC_EX_FLAGS " -fsanitize=address")
endif()
add_test(NAME doc-examples
  COMMAND sh ${CMAKE_SOURCE_DIR}/tests/docs/examples.sh $<TARGET_FILE:tlddoc>
          ${CMAKE_C_COMPILER} ${CMAKE_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR}/doc-examples tld "${TLDDOC_EX_FLAGS}")
add_test(NAME doc-examples-doc
  COMMAND sh ${CMAKE_SOURCE_DIR}/tests/docs/examples.sh $<TARGET_FILE:tlddoc>
          ${CMAKE_C_COMPILER} ${CMAKE_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR}/doc-examples-doc doc "${TLDDOC_EX_FLAGS}")
# those of tld_cloud.h against a mock provider as well, tests/cloud/mock_anthropic.py
if(CURL_FOUND AND NOT CMAKE_C_FLAGS MATCHES "-fsanitize=memory")
  set(TLDDOC_CURL "")
  foreach(d ${CURL_INCLUDE_DIRS})
    string(APPEND TLDDOC_CURL " -idirafter ${d}")
  endforeach()
  add_test(NAME doc-examples-cloud
    COMMAND sh ${CMAKE_SOURCE_DIR}/tests/docs/examples.sh $<TARGET_FILE:tlddoc>
            ${CMAKE_C_COMPILER} ${CMAKE_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR}/doc-examples-cloud cloud
            "${TLDDOC_EX_FLAGS}${TLDDOC_CURL}" $<TARGET_FILE:CURL::libcurl>)
endif()
