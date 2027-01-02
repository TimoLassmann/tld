# Example programs that no test runs: built with the same flags as everything else,
# never installed. triage.c, par.c, hello.c and tld_ask.c are built in tests/, whose
# tests run them.
find_package(Threads REQUIRED)

# agent: a chatbot whose LLM calls dummy tools (needs a real Ollama server to run)
add_executable(agent agent.c)
target_include_directories(agent PRIVATE ${CMAKE_SOURCE_DIR})
set_target_properties(agent PROPERTIES C_STANDARD 11 C_EXTENSIONS OFF)
target_link_libraries(agent PRIVATE m Threads::Threads)

# cloud: a local model and a Claude model in one program (tests/cloud runs it against mocks)
if(CURL_FOUND)
  # batch: a summary of each file, in a batch at half the price
  foreach(program cloud batch)
    add_executable(${program} ${program}.c)
    target_include_directories(${program} PRIVATE ${CMAKE_SOURCE_DIR})
    set_target_properties(${program} PROPERTIES C_STANDARD 11 C_EXTENSIONS OFF)
    target_link_libraries(${program} PRIVATE m Threads::Threads CURL::libcurl)
  endforeach()
endif()
