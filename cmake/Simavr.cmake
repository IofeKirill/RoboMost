# Pinned, vendored simavr CPU/peripheral engine; the isolated helper links this.
enable_language(C)
set(ROBOMOST_SIMAVR_ROOT "${CMAKE_CURRENT_LIST_DIR}/../third_party/simavr")
file(GLOB ROBOMOST_SIMAVR_SOURCES CONFIGURE_DEPENDS
 "${ROBOMOST_SIMAVR_ROOT}/sim/sim_*.c"
 "${ROBOMOST_SIMAVR_ROOT}/sim/avr_*.c")
list(REMOVE_ITEM ROBOMOST_SIMAVR_SOURCES
 "${ROBOMOST_SIMAVR_ROOT}/sim/sim_elf.c"
 "${ROBOMOST_SIMAVR_ROOT}/sim/sim_gdb.c")
add_library(robomost_simavr STATIC ${ROBOMOST_SIMAVR_SOURCES}
 "${ROBOMOST_SIMAVR_ROOT}/cores/sim_mega328.c"
 "${ROBOMOST_SIMAVR_ROOT}/cores/sim_megax8.c"
 "${ROBOMOST_SIMAVR_ROOT}/cores/sim_mega2560.c"
 "${ROBOMOST_SIMAVR_ROOT}/port/gdb_disabled.c")
set_target_properties(robomost_simavr PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON AUTOMOC OFF AUTORCC OFF)
target_include_directories(robomost_simavr PUBLIC "${ROBOMOST_SIMAVR_ROOT}/sim" "${ROBOMOST_SIMAVR_ROOT}/port"
 PRIVATE "${ROBOMOST_SIMAVR_ROOT}/cores" "${ROBOMOST_SIMAVR_ROOT}/avr-libc")
if(MSVC)
 set_property(TARGET robomost_simavr PROPERTY C_STANDARD 11)
 target_compile_options(robomost_simavr PRIVATE "/FI${ROBOMOST_SIMAVR_ROOT}/port/win_compat.h")
elseif(WIN32)
 target_compile_options(robomost_simavr PRIVATE -include "${ROBOMOST_SIMAVR_ROOT}/port/win_compat.h")
else()
 target_link_libraries(robomost_simavr PUBLIC m)
endif()
