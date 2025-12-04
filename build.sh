#!/bin/bash

command -v cmake >/dev/null 2>&1

if [[ $? -ne 0 ]]; then
    echo "CMake is not installed. Installing build-essential and cmake..."
    sudo apt-get update && sudo apt-get install -y build-essential cmake
else
    echo "CMake is already installed."
fi

command -v protoc >/dev/null 2>&1

if [[ $? -ne 0 ]]; then
    echo "Protobuf compiler not found. Installing development libraries..."
    sudo apt-get update && sudo apt-get install -y libprotobuf-dev protobuf-compiler
else
    echo "Protobuf development libraries are likely already installed."
fi

dpkg -s uuid-dev &> /dev/null

if [[ $? -ne 0 ]]; then
    echo "UUID development library not found. Installing..."
    sudo apt-get update && sudo apt-get install -y uuid-dev
else
    echo "UUID development library is already installed."
fi

dpkg -s librabbitmq-dev &> /dev/null

if [[ $? -ne 0 ]]; then
    echo "rabbitmq-c development library not found. Installing..."
    sudo apt-get update && sudo apt-get install -y librabbitmq-dev
else
    echo "rabbitmq-c development library is already installed."
fi



if ! dpkg -s libboost-all-dev &> /dev/null; then
    echo "Boost development libraries not found. Installing now..."
    apt-get update
    apt-get install -y libboost-all-dev
else
    echo "Boost development libraries are already installed."
fi

mkdir -p build
cd build
cmake -DCMAKE_BUILD_TYPE=Debug ..
make -j$(nproc 2>/dev/null || echo 4)