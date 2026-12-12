add_library(assistantaudio STATIC Recorder.cpp FlacEncoder.cpp)
set_target_properties(assistantaudio PROPERTIES POSITION_INDEPENDENT_CODE ON AUTOMOC ON)
target_include_directories(assistantaudio PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(assistantaudio PUBLIC Qt6::Core PkgConfig::PULSE PkgConfig::FLAC)
