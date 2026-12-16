###############################
# BG Build Versioning System #
###############################

BGBuildLogger(${Green} "Configuring Versioning System")

# Versions of this NES and its Netmorph as `git describe` gives them (e.g.
# "1.9.0" or "1.8.0-29-g07f5ed440-dirty"), so stored-item metadata and
# Manage/ServerInfo name the code that actually ran. Read when CMake
# configures (Tools/Build.sh configures on every build).
find_package(Git QUIET)
set(NES_GIT_DESCRIBE "${CMAKE_PROJECT_VERSION}")
set(NETMORPH_GIT_DESCRIBE "unknown")
if (GIT_FOUND)
  execute_process(COMMAND ${GIT_EXECUTABLE} describe --tags --always --dirty
                  WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
                  OUTPUT_VARIABLE NES_DESCRIBE_OUT OUTPUT_STRIP_TRAILING_WHITESPACE
                  RESULT_VARIABLE NES_DESCRIBE_RESULT ERROR_QUIET)
  if (NES_DESCRIBE_RESULT EQUAL 0 AND NOT NES_DESCRIBE_OUT STREQUAL "")
    set(NES_GIT_DESCRIBE "${NES_DESCRIBE_OUT}")
  endif()
  execute_process(COMMAND ${GIT_EXECUTABLE} describe --tags --always --dirty
                  WORKING_DIRECTORY ${LIB_DIR}/NetmorphCMake
                  OUTPUT_VARIABLE NM_DESCRIBE_OUT OUTPUT_STRIP_TRAILING_WHITESPACE
                  RESULT_VARIABLE NM_DESCRIBE_RESULT ERROR_QUIET)
  if (NM_DESCRIBE_RESULT EQUAL 0 AND NOT NM_DESCRIBE_OUT STREQUAL "")
    set(NETMORPH_GIT_DESCRIBE "${NM_DESCRIBE_OUT}")
  endif()
endif()
message(" -- NES version ${NES_GIT_DESCRIBE}, Netmorph version ${NETMORPH_GIT_DESCRIBE}")

message(" -- Configuring File Version.h.in")
configure_File(${CMAKE_SCRIPTS_DIR}/VersioningSystem/Version.h.in ${SRC_DIR}/Info/Static/VersioningSystem/Version.h)
message(" -- Adding Version Header Target")
add_subdirectory(${SRC_DIR}/Info/Static/VersioningSystem)

BGBuildLogger(${BoldGreen} "Finished Configuring Versioning System")