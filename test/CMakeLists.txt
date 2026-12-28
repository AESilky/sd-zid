# Program: Z80 Assembler Test - Exercises single-line Z80 assembly & round-trip verification
add_executable(z80asmtest
    asm_test.c
    z80allbin.c
)

target_include_directories(z80asmtest PUBLIC
    ${CMAKE_CURRENT_LIST_DIR}
)

target_link_libraries(z80asmtest PRIVATE
    z80asm
    z80dasm
)


# Program: Z80 Disassembler Test - Disassembles all Z80 instructions
add_executable(z80datest
    dasm_test.c
    z80allbin.c
)

target_include_directories(z80datest PUBLIC
    ${CMAKE_CURRENT_LIST_DIR}
)

target_link_libraries(z80datest PRIVATE
    z80dasm
)
