# Mombo Quest for the Xbox 360.
#
#   Xbox:  cmake -S . -B build-xbox -G Ninja -DCMAKE_TOOLCHAIN_FILE=$HOME/xsdk/cmake/xsdk.cmake -DXSDK_TOOLCHAIN=$HOME/xsdk-gcc
#   PC:    cmake -S . -B build-pc -G Ninja      (software renderer, screenshots and scripted input, for testing)
cmake_minimum_required(VERSION 3.20)
project(mombo CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

file(GLOB ENGINE src/*.cpp)
list(REMOVE_ITEM ENGINE ${CMAKE_CURRENT_SOURCE_DIR}/src/platform_pc.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/platform_xbox.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/src/testbot_pc.cpp)
file(GLOB SCRIPTS src/scripts/*.cpp)

if(COMMAND xsdk_add_xex)
	add_executable(mombo ${ENGINE} ${SCRIPTS} src/platform_xbox.cpp)
	target_compile_options(mombo PRIVATE -O2 -fcoroutines)
	xsdk_add_shaders(mombo shaders/sprite.vert shaders/sprite.frag shaders/sdf.frag)
	xsdk_add_xex(mombo TITLE_ID 0x4D4F4D42 NAME "Mombo Quest")
else()
	add_executable(mombo_pc ${ENGINE} ${SCRIPTS} src/platform_pc.cpp src/testbot_pc.cpp)
	target_compile_options(mombo_pc PRIVATE -O2 -g -Wall -Wno-unused-parameter)
endif()
