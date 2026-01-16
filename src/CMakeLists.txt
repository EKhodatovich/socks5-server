cmake_minimum_required(VERSION 3.10)
project(socks5_server CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Threads REQUIRED)

add_executable(socks5_server main.cpp)

target_compile_definitions(socks5_server PRIVATE DEBUG)

# Link libraries
target_link_libraries(socks5_server PRIVATE
	Threads::Threads
)

# Add pthread flags for compatibility
set_target_properties(socks5_server PROPERTIES
	CXX_STANDARD 17
	CXX_STANDARD_REQUIRED ON
	CXX_EXTENSIONS OFF
)