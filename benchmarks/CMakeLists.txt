add_executable(bench_matmul compute/matmul.cpp)
target_link_libraries(bench_matmul PRIVATE caldera)
target_include_directories(bench_matmul PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_executable(bench_stream memory/stream.cpp)
target_link_libraries(bench_stream PRIVATE caldera)
target_include_directories(bench_stream PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_executable(bench_allocator memory/allocator.cpp)
target_link_libraries(bench_allocator PRIVATE caldera)
target_include_directories(bench_allocator PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_executable(bench_scheduling scheduling/overhead.cpp)
target_link_libraries(bench_scheduling PRIVATE caldera)
target_include_directories(bench_scheduling PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  foreach(bench bench_matmul bench_stream bench_allocator bench_scheduling)
    target_compile_options(${bench} PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
  endforeach()
endif()
