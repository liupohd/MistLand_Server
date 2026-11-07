cmake_minimum_required(VERSION 3.20)
project(MistLandServer LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Todos os executaveis na mesma pasta (Visual Studio acrescenta Debug/Release).
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/MistLand")

add_library(MistLandServerCommon STATIC
    src/servercommon/Net.cpp
    src/inventory/InventoryDomain.cpp
)
target_include_directories(MistLandServerCommon PUBLIC src)

if(WIN32)
    target_link_libraries(MistLandServerCommon PUBLIC ws2_32)
endif()

add_executable(MistLand_LoginServer src/loginserver/main.cpp)
add_executable(MistLand_GatewayServer src/gateway/main.cpp)
add_executable(MistLand_Launcher src/launcher/main.cpp)
add_executable(MistLand_InstanceManager src/instancemanager/main.cpp)

foreach(service MistLand_LoginServer MistLand_GatewayServer MistLand_Launcher MistLand_InstanceManager)
    target_link_libraries(${service} PRIVATE MistLandServerCommon)
endforeach()

if(MSVC)
    target_compile_options(MistLandServerCommon PRIVATE /W4)
    foreach(service MistLand_LoginServer MistLand_GatewayServer MistLand_Launcher MistLand_InstanceManager)
        target_compile_options(${service} PRIVATE /W4)
    endforeach()
else()
    target_compile_options(MistLandServerCommon PRIVATE -Wall -Wextra -Wpedantic)
    foreach(service MistLand_LoginServer MistLand_GatewayServer MistLand_Launcher MistLand_InstanceManager)
        target_compile_options(${service} PRIVATE -Wall -Wextra -Wpedantic)
    endforeach()
endif()
