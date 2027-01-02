cmake_minimum_required(VERSION 3.25)
project(remuda_server LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

function(remuda_server_options target)
  target_compile_definitions(${target} PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_compile_options(${target} PRIVATE /W4 /WX /utf-8 /permissive-)
endfunction()

# The client uses this library too.
find_package(GameNetworkingSockets CONFIG REQUIRED)
add_library(remuda_net STATIC shared/remuda_net/connection.cpp shared/remuda_net/messages.cpp)
target_link_libraries(remuda_net PRIVATE GameNetworkingSockets::static ws2_32)
target_include_directories(remuda_net PUBLIC shared)
remuda_server_options(remuda_net)

if(PROJECT_IS_TOP_LEVEL)
  include(FetchContent)
  set(FETCHCONTENT_UPDATES_DISCONNECTED ON)
  set(DOCTEST_WITH_TESTS OFF CACHE BOOL "" FORCE)
  set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
  FetchContent_Declare(doctest GIT_REPOSITORY https://github.com/doctest/doctest.git GIT_TAG v2.4.12 GIT_SHALLOW ON)
  FetchContent_MakeAvailable(doctest)

  find_package(pugixml CONFIG REQUIRED)
  add_library(remuda_server_rules STATIC src/server.cpp src/settings.cpp)
  target_include_directories(remuda_server_rules PUBLIC src)
  target_link_libraries(remuda_server_rules PUBLIC remuda_net PRIVATE pugixml::pugixml)
  remuda_server_options(remuda_server_rules)

  add_executable(remuda-server src/main.cpp)
  target_link_libraries(remuda-server PRIVATE remuda_server_rules)
  remuda_server_options(remuda-server)

  enable_testing()
  add_executable(remuda-server-tests 
    tests/main.cpp tests/connection_test.cpp tests/messages_test.cpp tests/server_test.cpp tests/settings_test.cpp)
  target_link_libraries(remuda-server-tests PRIVATE remuda_server_rules doctest::doctest)
  remuda_server_options(remuda-server-tests)
  foreach(suite connection messages server settings)
    add_test(NAME ${suite} COMMAND remuda-server-tests "--source-file=*${suite}_test.cpp")
  endforeach()
endif()
