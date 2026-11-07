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
    src/inventory/InventoryBatch.cpp
    src/inventory/InventoryCapacity.cpp
    src/inventory/ItemLifecycle.cpp
    src/inventory/ItemUsePlanner.cpp
    src/inventory/ItemRewardPlanner.cpp
    src/inventory/EquipmentDomain.cpp
    src/inventory/EquipmentRolls.cpp
    src/inventory/EquipmentAdvancement.cpp
    src/inventory/EquipmentBalance.cpp
    src/progression/ProgressionDomain.cpp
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

# L01C: Native database-backed inventory, never a fake in-memory backend.
# If MariaDB Connector/C is not available, existing services keep building
# but inventory persistence is NOT enabled.
option(MISTLAND_ENABLE_INVENTORY_DB "Enable inventory persistence after module port and MySQL setup" OFF)
if(MISTLAND_ENABLE_INVENTORY_DB)
    find_path(MISTLAND_SQL_INCLUDE_DIR NAMES mysql.h PATH_SUFFIXES mariadb mysql)
    find_library(MISTLAND_SQL_LIBRARY NAMES mariadb libmariadb mysqlclient)
endif()
if(MISTLAND_ENABLE_INVENTORY_DB AND MISTLAND_SQL_INCLUDE_DIR AND MISTLAND_SQL_LIBRARY)
    target_sources(MistLandServerCommon PRIVATE
        src/inventory/MySqlInventoryRepository.cpp)
    target_include_directories(MistLandServerCommon PRIVATE
        ${MISTLAND_SQL_INCLUDE_DIR})
    target_link_libraries(MistLandServerCommon PUBLIC ${MISTLAND_SQL_LIBRARY})
    target_compile_definitions(MistLandServerCommon PUBLIC MISTLAND_WITH_MARIADB=1)
    message(STATUS "MistLand: MariaDB/MySQL native inventory backend enabled")
else()
    message(STATUS "MistLand: inventory persistence disabled until MySQL integration phase")
endif()


# Opt-in regression suite for the CURRENT inventory domain. No fake backend,
# extra runtime service or project branch is created by default.
option(MISTLAND_BUILD_INVENTORY_REGRESSION_TESTS
       "Build deterministic regression checks for bag and storage" OFF)
if(MISTLAND_BUILD_INVENTORY_REGRESSION_TESTS)
    enable_testing()
    add_executable(MistLand_InventoryRegression
        tests/inventory/InventoryRegression.cpp)
    target_link_libraries(MistLand_InventoryRegression PRIVATE
        MistLandServerCommon)
    add_test(NAME MistLand_InventoryRegression
             COMMAND MistLand_InventoryRegression)
endif()
