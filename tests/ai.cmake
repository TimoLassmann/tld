# Tests of the ai module. Programs are built from ./tld.h only, with the
# same compile flags as everything else in this build; tests/ai/run.sh drives them
# against tests/ai/mock_ollama.py. No test ever talks to a real Ollama server.
find_package(Threads REQUIRED)

function(ai_program name src)
  add_executable(${name} ${src})
  target_include_directories(${name} PRIVATE ${CMAKE_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/ai)
  set_target_properties(${name} PROPERTIES C_STANDARD 11 C_EXTENSIONS OFF)
  target_link_libraries(${name} PRIVATE m Threads::Threads)
endfunction()

ai_program(ai-triage ${CMAKE_SOURCE_DIR}/examples/triage.c)
ai_program(ai-par ${CMAKE_SOURCE_DIR}/examples/par.c)
ai_program(ai-hello ${CMAKE_SOURCE_DIR}/examples/hello.c)
ai_program(ai-opts ai/opts.c)
ai_program(ai-text ai/text.c)
ai_program(ai-apis ai/apis.c)
ai_program(ai-special ai/special.c)
ai_program(ai-dyn ai/dyn.c)
ai_program(ai-defaults ai/defaults.c)
ai_program(ai-arena ai/arena.c)
add_test(NAME ai-arena COMMAND ai-arena)
ai_program(ai-nearest ai/nearest.c)
add_test(NAME ai-nearest COMMAND ai-nearest)
# list members of AI_STRUCT and ai_fill_dyn, without a server (run.sh json runs it
# against the mock too)
ai_program(ai-list ai/list.c)
add_test(NAME ai-list COMMAND ai-list)
# optional members, opt(kind), of every kind, without a server (run.sh optional runs it
# against the mock too)
ai_program(ai-optional ai/optional.c)
add_test(NAME ai-optional-local COMMAND ai-optional)
# conversations with tools: argument checks and replies without a server (run.sh
# toolcalls runs it against the mock too)
ai_program(ai-chat ai/chat.c)
add_test(NAME ai-chat COMMAND ai-chat)
# connections kept open between requests, against a scripted server of its own
ai_program(ai-conn ai/conn.c)
add_test(NAME ai-conn COMMAND ai-conn)
set_tests_properties(ai-conn PROPERTIES TIMEOUT 300)
# replies delivered while the model writes them, ai_opts.on_text, against a scripted server
# of its own (run.sh streamed has them against the mock). A reply over the size limit is half
# a gigabyte: a test of its own, which the slower sanitizer builds leave out.
ai_program(ai-stream ai/stream.c)
add_test(NAME ai-stream COMMAND ai-stream)
set_tests_properties(ai-stream PROPERTIES TIMEOUT 600)
if(NOT CMAKE_BUILD_TYPE MATCHES ASAN AND NOT CMAKE_C_FLAGS MATCHES "-fsanitize")
  add_test(NAME ai-stream-limit COMMAND ai-stream limit)
  set_tests_properties(ai-stream-limit PROPERTIES TIMEOUT 300)
endif()
# a C function in place of the server, ai_config.send (run.sh send)
ai_program(ai-send ai/send.c)
# models of a backend beside local ones, ai_backend, and ai_total, without a server (run.sh
# backend has them beside the mock)
ai_program(ai-backend ai/backend.c)
add_test(NAME ai-backend-local COMMAND ai-backend)
set_tests_properties(ai-backend-local PROPERTIES TIMEOUT 300)
ai_program(oom-ai ${CMAKE_CURRENT_SOURCE_DIR}/oom/oom_ai.c)
# by hand only, never in ctest: one request per model to a real server, to see which
# models enforce maxLength (ai_field.max_len; see the top of ai/live_max_len.c)
ai_program(ai-live-max-len ai/live_max_len.c)

set(AI_RUN sh ${CMAKE_CURRENT_SOURCE_DIR}/ai/run.sh)
foreach(group plumbing noserver http json cache defaults oom toolcalls optional send streamed backend)
  add_test(NAME ai-${group}
    COMMAND ${AI_RUN} ${group} $<TARGET_FILE_DIR:ai-triage>
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
  set_tests_properties(ai-${group} PROPERTIES TIMEOUT 300)
endforeach()

add_test(NAME ai-compile
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/ai/compile.sh ${CMAKE_C_COMPILER} ${CMAKE_CURRENT_BINARY_DIR}
  WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})

# ASan + UBSan: in an ASAN build the programs above already carry the sanitizers
# (configure with -DCMAKE_BUILD_TYPE=ASAN -DCMAKE_C_FLAGS="-fsanitize=undefined
# -fno-sanitize-recover=undefined"); this test also fails on any sanitizer report.
if(CMAKE_BUILD_TYPE MATCHES ASAN)
  add_test(NAME ai-sanitize
    COMMAND ${AI_RUN} sanitize $<TARGET_FILE_DIR:ai-triage>
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
  set_tests_properties(ai-sanitize PROPERTIES TIMEOUT 600)
else()
  # TSan cannot be combined with ASan, so it gets its own targets in other builds.
  include(CheckCSourceCompiles)
  set(CMAKE_REQUIRED_FLAGS "-fsanitize=thread")
  set(CMAKE_REQUIRED_LINK_OPTIONS "-fsanitize=thread")
  check_c_source_compiles("int main(void){return 0;}" AI_HAVE_TSAN)
  unset(CMAKE_REQUIRED_FLAGS)
  unset(CMAKE_REQUIRED_LINK_OPTIONS)
  if(AI_HAVE_TSAN)
    foreach(p par defaults send conn stream backend)
      if(p STREQUAL par)
        ai_program(ai-${p}-tsan ${CMAKE_SOURCE_DIR}/examples/par.c)
      else()
        ai_program(ai-${p}-tsan ai/${p}.c)
      endif()
      target_compile_options(ai-${p}-tsan PRIVATE -fsanitize=thread -g -O1)
      target_link_options(ai-${p}-tsan PRIVATE -fsanitize=thread)
    endforeach()
    add_test(NAME ai-tsan
      COMMAND ${AI_RUN} tsan $<TARGET_FILE_DIR:ai-triage>
      WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    set_tests_properties(ai-tsan PROPERTIES TIMEOUT 600)
  endif()
endif()
