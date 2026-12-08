cmake_minimum_required(VERSION 3.16)
project(yt_dlp_cpp CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(OpenSSL REQUIRED) # headers + libcrypto; List AES is a literal
# port of the Python native path, *_bytes wrappers use EVP (see src/aes.cpp);
# OpenSSL is also a cross-check in test_aes (EVP CBC must match the port).

add_library(ytdlp_cpp
  src/aes.cpp
  src/cache.cpp
  src/cookies.cpp
  src/cookies_jar.cpp
  src/cookies_safari.cpp
  src/cookies_sqlite.cpp
  src/devalue.cpp
  src/downloader_common.cpp
  src/downloader_dash.cpp
  src/downloader_external.cpp
  src/downloader_f4m.cpp
  src/downloader_fragment.cpp
  src/downloader_http.cpp
  src/downloader_hls.cpp
  src/downloader_ism.cpp
  src/downloader_registry.cpp
  src/extractor_common.cpp
  src/extractor_base.cpp
  src/extractor_manifests.cpp
  src/extractor_net.cpp
  src/extractors_group1.cpp
  src/extractors_group2.cpp
  src/extractors_group3.cpp
  src/extractors_group4.cpp
  src/extractors_group5.cpp
  src/extractors_group6.cpp
  src/extractors_group7.cpp
  src/extractors_group8.cpp
  src/extractors_group9.cpp
  src/extractors_group10.cpp
  src/extractors_group11.cpp
  src/extractors_group12.cpp
  src/extractors_group13.cpp
  src/extractors_group14.cpp
  src/extractors_group15.cpp
  src/extractors_group16.cpp
  src/extractors_group17.cpp
  src/extractors_group18.cpp
  src/extractors_group19.cpp
  src/extractors_group20.cpp
  src/extractors_group21.cpp
  src/extractors_group22.cpp
  src/extractors_group23.cpp
  src/extractors_group24.cpp
  src/extractors_group25.cpp
  src/extractors_group26.cpp
  src/extractors_group27.cpp
  src/extractor_search.cpp
  src/format_sorter.cpp
  src/infodict.cpp
  src/jsinterp.cpp
  src/jsruntime.cpp
  src/minicurses.cpp
  src/networking.cpp
  src/pp_embedthumbnail.cpp
  src/pp_exec.cpp
  src/pp_ffmpeg.cpp
  src/pp_metadataparser.cpp
  src/plugins.cpp
  src/pp_modify_chapters.cpp
  src/pp_movefiles.cpp
  src/pp_sponsorblock.cpp
  src/pp_xattr.cpp
  src/postprocessor.cpp
  src/process_runner.cpp
  src/progress.cpp
  src/socks.cpp
  src/update.cpp
  src/utils_date.cpp
  src/utils_html.cpp
  src/utils_legacy.cpp
  src/utils_misc.cpp
  src/utils_networking.cpp
  src/utils_parse.cpp
  src/utils_url.cpp
  src/utils_str.cpp
  src/webvtt.cpp
  src/xml_mini.cpp
  src/youtubedl.cpp
  src/youtubedl_extract.cpp
  src/options.cpp
  src/traversal.cpp
)
target_include_directories(ytdlp_cpp PUBLIC src)
target_link_libraries(ytdlp_cpp PUBLIC OpenSSL::Crypto)

find_package(Threads REQUIRED)
enable_testing()
foreach(t aes cache cookies devalue downloader_common downloader_dash downloader_external downloader_f4m downloader_fragment downloader_hls downloader_http downloader_ism downloader_registry embedthumbnail extractor_base extractor_common extractor_manifests extractor_net extractor_search extractors_group1 extractors_group2 extractors_group3 extractors_group4 extractors_group5 extractors_group6 extractors_group7 extractors_group8 extractors_group9 extractors_group10 extractors_group11 extractors_group12 extractors_group13 extractors_group14 extractors_group15 extractors_group16 extractors_group17 extractors_group18 extractors_group19 extractors_group20 extractors_group21 extractors_group22 extractors_group23 extractors_group24 extractors_group25 extractors_group26 extractors_group27 format_sorter jsinterp jsruntime metadataparser minicurses modify_chapters networking options plugins postprocessor pp_ffmpeg progress socks sponsorblock traversal update utils_html utils_legacy utils_misc utils_networking utils_parse utils_url webvtt youtubedl youtubedl_extract)
  add_executable(test_${t} tests/test_${t}.cpp)
  target_link_libraries(test_${t} PRIVATE ytdlp_cpp)
  target_include_directories(test_${t} PRIVATE tests)
  add_test(NAME ${t} COMMAND test_${t})
endforeach()
# socks / progress / minicurses tests need threads explicitly on some toolchains
target_link_libraries(test_socks PRIVATE Threads::Threads)
target_link_libraries(test_progress PRIVATE Threads::Threads)
target_link_libraries(test_minicurses PRIVATE Threads::Threads)

# Benchmarks: built but NOT registered with ctest.
add_executable(bench_aes benchmarks/bench_aes.cpp)
target_link_libraries(bench_aes PRIVATE ytdlp_cpp)
