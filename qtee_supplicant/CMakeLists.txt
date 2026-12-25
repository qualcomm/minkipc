project(qtee_supplicant C)

# ''Source files''.

set(SRC
	src/qtee_supplicant.c
	src/listener_mngr.c
	src/listener_mngr.h
)

# ''Built binary''.

add_executable(${PROJECT_NAME} ${SRC})

# ''Optional Flags''.

if(BUILD_TIME_LISTENER)
	target_compile_definitions(${PROJECT_NAME}
		PRIVATE -DTIME_LISTENER)
endif()

if(BUILD_TA_AUTOLOAD_LISTENER)
	target_compile_definitions(${PROJECT_NAME}
		PRIVATE -DTA_AUTOLOAD_LISTENER)
endif()

target_compile_definitions(${PROJECT_NAME}
	PRIVATE PLUGIN_PATH="${PLUGIN_FULL_DIR}/")

if(BUILD_FS_LISTENER)
	target_compile_definitions(${PROJECT_NAME}
		PRIVATE -DFS_LISTENER)
endif()

if(BUILD_GPFS_LISTENER)
	target_compile_definitions(${PROJECT_NAME}
		PRIVATE -DGPFS_LISTENER)
endif()

if(BUILD_RPMB_LISTENER)
	target_compile_definitions(${PROJECT_NAME}
		PRIVATE -DRPMB_LISTENER)
endif()

# ''Headers and dependencies''.

target_link_libraries(${PROJECT_NAME}
	PRIVATE dl
)

install(TARGETS ${PROJECT_NAME} DESTINATION "${CMAKE_INSTALL_BINDIR}")

configure_file(sfs_config.in sfs_config @ONLY)
install(PROGRAMS "${CMAKE_CURRENT_BINARY_DIR}/sfs_config" DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}")

if (DEFINED SYSTEMD_UNIT_DIR AND NOT "${SYSTEMD_UNIT_DIR}" STREQUAL "")
	if(BUILD_MANPAGES)
		find_program(LOWDOWN_EXECUTABLE NAMES lowdown NO_CMAKE_FIND_ROOT_PATH)
		if(NOT LOWDOWN_EXECUTABLE OR NOT EXISTS "${LOWDOWN_EXECUTABLE}")
			message(FATAL_ERROR "lowdown is required when BUILD_MANPAGES is enabled")
		endif()

		set(SERVICE_MANPAGE "${CMAKE_CURRENT_BINARY_DIR}/minkipc-systemd-services.7")
		add_custom_command(OUTPUT "${SERVICE_MANPAGE}"
			COMMAND "${LOWDOWN_EXECUTABLE}" -s -Tman
				-M title=minkipc-systemd-services -M section=7 -M date=
				-o "${SERVICE_MANPAGE}" "${CMAKE_CURRENT_SOURCE_DIR}/systemd-services.md"
			DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/systemd-services.md"
			VERBATIM
		)
		add_custom_target(qtee_supplicant_manpage ALL DEPENDS "${SERVICE_MANPAGE}")
		install(FILES "${SERVICE_MANPAGE}" DESTINATION "${CMAKE_INSTALL_MANDIR}/man7")
	endif()

	configure_file(qteesupplicant.service.in qteesupplicant.service @ONLY)
	install(FILES "${CMAKE_CURRENT_BINARY_DIR}/qteesupplicant.service" DESTINATION "${SYSTEMD_UNIT_DIR}")
	configure_file(sfsconfig.service.in sfsconfig.service @ONLY)
	install(FILES "${CMAKE_CURRENT_BINARY_DIR}/sfsconfig.service" DESTINATION "${SYSTEMD_UNIT_DIR}")
endif()
if (DEFINED UDEV_DIR AND NOT "${UDEV_DIR}" STREQUAL "")
	configure_file(qcomtee-udev.rules.in 99-qcomtee-udev.rules @ONLY)
	install(FILES "${CMAKE_CURRENT_BINARY_DIR}/99-qcomtee-udev.rules" DESTINATION ${UDEV_DIR})
endif()
