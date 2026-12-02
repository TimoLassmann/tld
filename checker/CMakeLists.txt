# tldcheck: built with tld (the root CMakeLists.txt adds this directory), or on its own with
# cmake -S checker -B <dir>.
cmake_minimum_required(VERSION 3.16)

if(NOT TARGET tld-dev)
  # on its own: compile tld.h from the repository one level up
  project(tldcheck C)
  set(CMAKE_C_STANDARD 11)
  set(CMAKE_C_STANDARD_REQUIRED ON)
  find_package(Threads REQUIRED)
  add_library(tld-dev STATIC src/impl.c)
  target_include_directories(tld-dev PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
  target_link_libraries(tld-dev PUBLIC m Threads::Threads)
  enable_testing()
endif()

add_library(tc STATIC src/project.c src/split.c src/screen.c src/explain.c src/report.c)
target_include_directories(tc PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_options(tc PRIVATE -Wall -Wextra)
target_link_libraries(tc PUBLIC tld-dev m Threads::Threads)

add_executable(tldcheck src/main.c)
target_compile_options(tldcheck PRIVATE -Wall -Wextra)
target_link_libraries(tldcheck PRIVATE tc)
install(TARGETS tldcheck RUNTIME DESTINATION bin)

foreach(t split project screen)
  add_executable(test_tc_${t} tests/test_${t}.c)
  target_compile_options(test_tc_${t} PRIVATE -Wall -Wextra)
  target_link_libraries(test_tc_${t} PRIVATE tc)
  add_test(NAME tldcheck_${t} COMMAND test_tc_${t} ${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures)
  set_tests_properties(tldcheck_${t} PROPERTIES LABELS tldcheck)
endforeach()
