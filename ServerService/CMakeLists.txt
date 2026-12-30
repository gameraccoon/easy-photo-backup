# Copyright (C) Pavel Grebnev 2026
# Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

cmake_minimum_required(VERSION 3.22.1)

set(SERVER_SERVICE_ROOT ${CMAKE_CURRENT_LIST_DIR})

set(SERVER_SERVICE_SRC_DIR ${SERVER_SERVICE_ROOT}/src)

add_executable(ServerService)

set_target_properties(ServerService PROPERTIES OUTPUT_NAME "${APP_NAME_PREFIX}-service")

if(MSVC)
	target_compile_options(ServerService PRIVATE /W4 /WX)
else()
	target_compile_options(ServerService PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

target_include_directories(ServerService PRIVATE
	${MAIN_ROOT}/CommonShared/include
	${MAIN_ROOT}/ServerShared/include
	${MAIN_ROOT}/ServerService/include
)

target_sources(ServerService PRIVATE
	${SERVER_SERVICE_SRC_DIR}/arguments_parser.cpp
	${SERVER_SERVICE_SRC_DIR}/main.cpp
	${SERVER_SERVICE_SRC_DIR}/service_logic.cpp
)

target_link_libraries(ServerService
	PRIVATE
		ServerShared
		CommonShared
)

if(MSVC)
    set_target_properties(ServerService PROPERTIES
        VS_DEBUGGER_COMMAND_ARGUMENTS "--pairingApp \"powershell.exe -ExecutionPolicy Bypass -File $(SolutionDir)\\..\\ServerPairing\\pairing_windows_cli.ps1\""
    )
elseif(UNIX)
    set(LINUX_SCRIPT_PATH "${MAIN_ROOT}/ServerPairing/pairing_linux_cli_bash.sh")

    add_custom_target(run_ServerService
        COMMAND ServerService --pairingApp "${LINUX_SCRIPT_PATH}"
        DEPENDS ServerService
        WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
        USES_TERMINAL
    )
endif()
