cmake_minimum_required(VERSION 3.16)

project(SayonaraLiveLyrics VERSION 1.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(BUILD_PREVIEW "Build the standalone demo/rendering preview" OFF)

# Sayonara 1.12 links Qt 5 (usually 5.15).  Prefer Qt 5 when both versions are
# installed so the plugin matches the host ABI; -DSAYONARA_LYRICS_QT_MAJOR=6
# builds the same sources against Qt 6 for development.
set(SAYONARA_LYRICS_QT_MAJOR "AUTO" CACHE STRING "Qt major version (AUTO, 5 or 6)")
set_property(CACHE SAYONARA_LYRICS_QT_MAJOR PROPERTY STRINGS AUTO 5 6)

if(SAYONARA_LYRICS_QT_MAJOR STREQUAL "AUTO")
	find_package(QT NAMES Qt5 Qt6 REQUIRED COMPONENTS Core Widgets Network)
else()
	set(QT_VERSION_MAJOR "${SAYONARA_LYRICS_QT_MAJOR}")
endif()

find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Core Widgets Network)

message(STATUS "Building Sayonara Live Lyrics against Qt ${QT_VERSION_MAJOR}")

add_library(sayonara_live_lyrics_core STATIC
	data/live_lyrics_resources.qrc
	sdk/LiveLyricsHost.h
	src/LrcDocument.cpp
	src/LrcDocument.h
	src/LrcParser.cpp
	src/LrcParser.h
	src/LyricsTypes.cpp
	src/LyricsTypes.h
	src/LyricsRepository.cpp
	src/LyricsRepository.h
	src/LyricsView.cpp
	src/LyricsView.h
	src/LyricsWidget.cpp
	src/LyricsWidget.h
)

target_include_directories(sayonara_live_lyrics_core
	PUBLIC
		${CMAKE_CURRENT_SOURCE_DIR}/src
		${CMAKE_CURRENT_SOURCE_DIR}/sdk
)

target_compile_definitions(sayonara_live_lyrics_core
	PRIVATE SAYONARA_LIVE_LYRICS_VERSION="${PROJECT_VERSION}"
)

target_link_libraries(sayonara_live_lyrics_core
	PUBLIC
		Qt${QT_VERSION_MAJOR}::Core
		Qt${QT_VERSION_MAJOR}::Widgets
		Qt${QT_VERSION_MAJOR}::Network
)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
	target_compile_options(sayonara_live_lyrics_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_library(sayonara_live_lyrics MODULE
	src/LiveLyricsPlugin.cpp
	src/LiveLyricsPlugin.h
	sdk/LiveLyricsPluginInterface.h
)

target_link_libraries(sayonara_live_lyrics PRIVATE sayonara_live_lyrics_core)

set_target_properties(sayonara_live_lyrics PROPERTIES
	OUTPUT_NAME "sayonara-live-lyrics"
	PREFIX "lib"
)

include(GNUInstallDirs)
install(TARGETS sayonara_live_lyrics
	LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}/sayonara/plugins"
	RUNTIME DESTINATION "${CMAKE_INSTALL_LIBDIR}/sayonara/plugins"
)

include(CTest)
if(BUILD_TESTING)
	find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Test)

	add_executable(sayonara_live_lyrics_tests
		test/TestCore.cpp
	)

	target_link_libraries(sayonara_live_lyrics_tests
		PRIVATE
			sayonara_live_lyrics_core
			Qt${QT_VERSION_MAJOR}::Test
	)

	add_test(NAME sayonara_live_lyrics_core_tests COMMAND sayonara_live_lyrics_tests)

	add_executable(sayonara_live_lyrics_view_tests
		test/TestLyricsView.cpp
	)

	target_link_libraries(sayonara_live_lyrics_view_tests
		PRIVATE
			sayonara_live_lyrics_core
			Qt${QT_VERSION_MAJOR}::Test
	)

	add_test(NAME sayonara_live_lyrics_view_tests COMMAND sayonara_live_lyrics_view_tests)
	set_tests_properties(sayonara_live_lyrics_view_tests
		PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
	)
endif()

if(BUILD_PREVIEW)
	add_executable(sayonara_live_lyrics_preview
		preview/Main.cpp
	)
	target_link_libraries(sayonara_live_lyrics_preview PRIVATE sayonara_live_lyrics_core)
	target_compile_definitions(sayonara_live_lyrics_preview
		PRIVATE SAYONARA_LYRICS_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
	)
endif()
