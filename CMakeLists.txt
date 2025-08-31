cmake_minimum_required(VERSION 3.16)
project(quantlibSrv VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Boost REQUIRED COMPONENTS system thread)
find_package(Lua QUIET)
if(Lua_FOUND)
	message(STATUS "Found Lua: include=${LUA_INCLUDE_DIR} lib=${LUA_LIBRARIES}")
	add_definitions(-DHAVE_LUA)
else()
	message(WARNING "Lua not found - scripted barrier MC test and feature will be disabled.")
endif()

# Try Config-mode first
set(QUANTLIB_OK FALSE)
find_package(QuantLib QUIET CONFIG)
if(TARGET QuantLib::QuantLib)
	set(QUANTLIB_OK TRUE)
	set(QUANTLIB_LIB_TARGET QuantLib::QuantLib)
endif()

if(NOT QUANTLIB_OK)
	# Try pkg-config
	find_package(PkgConfig QUIET)
	if(PKG_CONFIG_FOUND)
		pkg_check_modules(QUANTLIB_PC QUIET QuantLib)
		if(QUANTLIB_PC_FOUND)
			set(QUANTLIB_OK TRUE)
			add_library(QuantLib::QuantLib INTERFACE IMPORTED)
			set_target_properties(QuantLib::QuantLib PROPERTIES
				INTERFACE_INCLUDE_DIRECTORIES "${QUANTLIB_PC_INCLUDE_DIRS}"
				INTERFACE_LINK_LIBRARIES     "${QUANTLIB_PC_LINK_LIBRARIES}")
			set(QUANTLIB_LIB_TARGET QuantLib::QuantLib)
		endif()
	endif()
endif()

if(NOT QUANTLIB_OK)
	# Manual fallback search
	# QuantLib headers live under ql/ (e.g., ql/quantlib.hpp)
	find_path(QUANTLIB_INCLUDE_DIR ql/quantlib.hpp
		HINTS $ENV{QuantLib_ROOT} ${QuantLib_ROOT} /usr/include /usr/local/include /opt/quantlib /opt/quantlib/include
		PATH_SUFFIXES include )
	find_library(QUANTLIB_LIBRARY NAMES QuantLib quantlib
		HINTS $ENV{QuantLib_ROOT} ${QuantLib_ROOT} /usr/lib /usr/local/lib /opt/quantlib/lib)
	if(QUANTLIB_INCLUDE_DIR AND QUANTLIB_LIBRARY)
		add_library(QuantLib::QuantLib UNKNOWN IMPORTED)
		set_target_properties(QuantLib::QuantLib PROPERTIES
			IMPORTED_LOCATION "${QUANTLIB_LIBRARY}"
			INTERFACE_INCLUDE_DIRECTORIES "${QUANTLIB_INCLUDE_DIR}")
		set(QUANTLIB_LIB_TARGET QuantLib::QuantLib)
		set(QUANTLIB_OK TRUE)
		message(STATUS "Found QuantLib (manual): inc=${QUANTLIB_INCLUDE_DIR} lib=${QUANTLIB_LIBRARY}")
	endif()
endif()

if(NOT QUANTLIB_OK)
	message(FATAL_ERROR "QuantLib not found. Install development package (e.g., libquantlib0-dev) or set QuantLib_DIR / QuantLib_ROOT / CMAKE_PREFIX_PATH.")
endif()

add_executable(pricing_service src/pricing_service.cpp src/mc_scripted_barrier.cpp)
if(Lua_FOUND)
	target_include_directories(pricing_service PRIVATE ${LUA_INCLUDE_DIR})
	target_link_libraries(pricing_service PRIVATE ${LUA_LIBRARIES})
endif()
target_link_libraries(pricing_service PRIVATE ${QUANTLIB_LIB_TARGET} Boost::system Boost::thread)
target_compile_definitions(pricing_service PRIVATE BOOST_ERROR_CODE_HEADER_ONLY)

add_executable(test_equity_option tests/test_equity_option.cpp)
target_link_libraries(test_equity_option PRIVATE ${QUANTLIB_LIB_TARGET})
enable_testing()
add_test(NAME equity_option_test COMMAND test_equity_option)

if(Lua_FOUND)
	add_executable(test_scripted_barrier tests/test_scripted_barrier.cpp src/mc_scripted_barrier.cpp)
	target_include_directories(test_scripted_barrier PRIVATE ${LUA_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/src)
	target_link_libraries(test_scripted_barrier PRIVATE ${QUANTLIB_LIB_TARGET} ${LUA_LIBRARIES})
	add_test(NAME scripted_barrier_test COMMAND test_scripted_barrier)
endif()
