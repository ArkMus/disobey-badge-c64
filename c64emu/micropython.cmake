# MicroPython user C module: c64emu
add_library(usermod_c64emu INTERFACE)

target_sources(usermod_c64emu INTERFACE
    ${CMAKE_CURRENT_LIST_DIR}/modc64emu.c
    ${CMAKE_CURRENT_LIST_DIR}/c64.c
)

target_include_directories(usermod_c64emu INTERFACE
    ${CMAKE_CURRENT_LIST_DIR}
)

# The emulator inner loop is hot: always optimise it for speed.
# ESP-IDF builds with -fno-jump-tables, which turns the 256-way opcode switch
# into a compare chain; the core never runs from flash-disabled ISR context,
# so jump tables (in flash rodata) are safe and much faster here.
set_source_files_properties(
    ${CMAKE_CURRENT_LIST_DIR}/c64.c
    PROPERTIES COMPILE_OPTIONS "-O2;-fjump-tables;-ftree-switch-conversion"
)

target_link_libraries(usermod INTERFACE usermod_c64emu)
