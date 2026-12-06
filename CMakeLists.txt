cmake_minimum_required(VERSION 3.16)
project(yt_dlp_cpp CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(OpenSSL REQUIRED) # headers + libcrypto; AES core is a literal
# port of the Python native path, OpenSSL is used only as a cross-check
# in test_aes (EVP CBC must match the ported CBC).

add_library(ytdlp_cpp
  src/aes.cpp
  src/cookies.cpp
  src/cookies_jar.cpp
  src/cookies_safari.cpp
  src/cookies_sqlite.cpp
  src/progress.cpp
  src/socks.cpp
  src/webvtt.cpp
)
target_include_directories(ytdlp_cpp PUBLIC src)
target_link_libraries(ytdlp_cpp PUBLIC OpenSSL::Crypto)

find_package(Threads REQUIRED)
enable_testing()
foreach(t aes cookies progress socks webvtt)
  add_executable(test_${t} tests/test_${t}.cpp)
  target_link_libraries(test_${t} PRIVATE ytdlp_cpp)
  target_include_directories(test_${t} PRIVATE tests)
  add_test(NAME ${t} COMMAND test_${t})
endforeach()
# socks / progress tests need threads explicitly on some toolchains
target_link_libraries(test_socks PRIVATE Threads::Threads)
target_link_libraries(test_progress PRIVATE Threads::Threads)
