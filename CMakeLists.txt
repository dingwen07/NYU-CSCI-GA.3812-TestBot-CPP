cmake_minimum_required(VERSION 3.16)

project(ExecutionBotsCpp)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Protobuf REQUIRED)


include(FetchContent)

FetchContent_Declare(
  SimpleAmqpClient
  GIT_REPOSITORY https://github.com/alanxz/SimpleAmqpClient.git
  GIT_TAG        v2.5.1
)
FetchContent_MakeAvailable(SimpleAmqpClient)

FetchContent_Declare(
  inih
  GIT_REPOSITORY https://github.com/benhoyt/inih.git
  GIT_TAG        r57
)
FetchContent_MakeAvailable(inih)

FetchContent_Declare(
    cpr
    GIT_REPOSITORY https://github.com/libcpr/cpr.git
    GIT_TAG        1.10.5  # Use a stable version
)
set(CPR_BUILD_TESTS OFF CACHE BOOL "Build cpr tests" FORCE)
set(CPR_ENABLE_SSL ON CACHE BOOL "Enable SSL support in cpr" FORCE)

FetchContent_MakeAvailable(cpr)

set(cpr_DIR "${CMAKE_BINARY_DIR}/_deps/cpr-src")

FetchContent_Declare(
    influxdb-cxx
    GIT_REPOSITORY https://github.com/offa/influxdb-cxx.git
    GIT_TAG        v0.7.2  # Use a specific tag for reproducible builds
    # Alternative: use the latest main branch
    # GIT_TAG        main
)
FetchContent_MakeAvailable(influxdb-cxx)


set(SOURCES
    src/main.cpp
    src/Communication.cpp
    src/Management.cpp
    src/ExecutionBot.cpp
    ${inih_SOURCE_DIR}/ini.c
    ${inih_SOURCE_DIR}/cpp/INIReader.cpp
)

file(GLOB PROTO_FILES "protos/*.proto")

protobuf_generate_cpp(PROTO_SRCS PROTO_HDRS ${PROTO_FILES})

add_executable(
    ${PROJECT_NAME}
    ${SOURCES}
    ${PROTO_SRCS}
)

target_include_directories(
    ${PROJECT_NAME}
    PRIVATE
    ${CMAKE_CURRENT_BINARY_DIR}
    ${Protobuf_Include_DIRS}
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${SimpleAmqpClient_SOURCE_DIR}/src
    ${inih_SOURCE_DIR}/cpp
)

target_link_libraries(
    ${PROJECT_NAME}
    PRIVATE
    ${Protobuf_LIBRARIES}
    SimpleAmqpClient
    uuid
    # inih
    cpr::cpr
    InfluxData::InfluxDB
)