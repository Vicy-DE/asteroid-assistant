add_executable(asteroid-assistant-cli cli.cpp)
target_link_libraries(asteroid-assistant-cli PRIVATE assistantcore assistantaudio)
install(TARGETS asteroid-assistant-cli DESTINATION ${CMAKE_INSTALL_BINDIR})
