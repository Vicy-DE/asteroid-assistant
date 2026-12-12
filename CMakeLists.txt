cmake_minimum_required(VERSION 3.16)

project(
	asteroid-assistant
	VERSION 0.1.0
	DESCRIPTION "Ask: a voice assistant for AsteroidOS"
	LANGUAGES CXX
)

option(BUILD_APP "Build the watch app (needs AsteroidApp6)" ON)
option(BUILD_CLI "Build asteroid-assistant-cli (needs libpulse-simple and libFLAC)" ON)
option(WITH_SIGNIN "Build the ChatGPT sign-in page (needs Qt WebEngine)" OFF)
option(BUILD_TESTS "Build the Qt Test suite" OFF)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
include(GNUInstallDirs)

find_package(Qt6 REQUIRED COMPONENTS Core Network Sql)
find_package(OpenSSL REQUIRED)

add_subdirectory(core)

if(BUILD_APP OR BUILD_CLI)
	find_package(PkgConfig REQUIRED)
	pkg_check_modules(PULSE REQUIRED IMPORTED_TARGET libpulse-simple)
	pkg_check_modules(FLAC REQUIRED IMPORTED_TARGET flac)
	add_subdirectory(audio)
endif()

if(BUILD_CLI)
	add_subdirectory(tools)
endif()

if(BUILD_APP)
	find_package(ECM REQUIRED NO_MODULE)
	find_package(AsteroidApp6 REQUIRED)
	set(CMAKE_MODULE_PATH ${ECM_MODULE_PATH} ${ASTEROID_MODULE_PATH})
	include(FeatureSummary)
	include(ECMFindQmlModule)
	include(Asteroid6CMakeSettings)
	include(Asteroid6Translations)
	find_package(Qt6 REQUIRED COMPONENTS Quick)
	pkg_check_modules(QRENCODE IMPORTED_TARGET libqrencode)

	ecm_find_qmlmodule(org.asteroid.controls 1.0)
	ecm_find_qmlmodule(Nemo.KeepAlive 1.1)
	ecm_find_qmlmodule(Nemo.Ngf 1.0)

	add_subdirectory(src)

	configure_file(${CMAKE_CURRENT_SOURCE_DIR}/asteroid-assistant.in ${CMAKE_BINARY_DIR}/asteroid-assistant @ONLY)
	install(PROGRAMS ${CMAKE_BINARY_DIR}/asteroid-assistant DESTINATION ${CMAKE_INSTALL_BINDIR})

	build_translations(i18n)
	generate_desktop(${CMAKE_SOURCE_DIR} asteroid-assistant)
	feature_summary(WHAT ALL FATAL_ON_MISSING_REQUIRED_PACKAGES)
endif()

if(WITH_SIGNIN)
	add_subdirectory(signin)
endif()

if(BUILD_TESTS)
	enable_testing()
	add_subdirectory(tests)
endif()
