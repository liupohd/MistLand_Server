cmake_minimum_required(VERSION 3.20)
project(MistLandServer LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(MistLandServerCommon STATIC
    src/servercommon/Net.cpp
)
target_include_directories(MistLandServerCommon PUBLIC src)

if(WIN32)
    target_link_libraries(MistLandServerCommon PUBLIC ws2_32)
endif()

add_executable(MistLand_LoginServer src/loginserver/main.cpp)
add_executable(MistLand_GatewayServer src/gateway/main.cpp)

target_link_libraries(MistLand_LoginServer PRIVATE MistLandServerCommon)
target_link_libraries(MistLand_GatewayServer PRIVATE MistLandServerCommon)

if(MSVC)
    target_compile_options(MistLandServerCommon PRIVATE /W4)
    target_compile_options(MistLand_LoginServer PRIVATE /W4)
    target_compile_options(MistLand_GatewayServer PRIVATE /W4)
else()
    target_compile_options(MistLandServerCommon PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(MistLand_LoginServer PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(MistLand_GatewayServer PRIVATE -Wall -Wextra -Wpedantic)
endif()
