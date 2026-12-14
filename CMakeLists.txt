cmake_minimum_required(VERSION 3.16)
project(zpong VERSION 2.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

# SDL 3.4 is the first version that can load PNG files on its own.
find_package(SDL3 3.4 REQUIRED CONFIG)

add_executable(zpong WIN32
  src/main.c src/game.c src/r3d.c src/text.c src/audio.c)
target_link_libraries(zpong PRIVATE SDL3::SDL3)
if(NOT MSVC)
  target_compile_options(zpong PRIVATE -Wall -Wextra)
  target_link_libraries(zpong PRIVATE m)
endif()

# The program looks for "assets" next to itself.
add_custom_command(TARGET zpong POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory
          ${CMAKE_SOURCE_DIR}/assets $<TARGET_FILE_DIR:zpong>/assets)

# Rules of the game, checked without opening a window.
enable_testing()
add_executable(sim_test tests/sim_test.c src/game.c)
target_include_directories(sim_test PRIVATE src)
if(NOT MSVC)
  target_link_libraries(sim_test PRIVATE m)
endif()
add_test(NAME simulation COMMAND sim_test)

install(TARGETS zpong RUNTIME DESTINATION bin)
install(DIRECTORY assets DESTINATION share/zpong)
