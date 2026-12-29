# Library: Z80 Assembler (obj only)
#
add_library(z80asm INTERFACE)

target_sources(z80asm INTERFACE
  ${CMAKE_CURRENT_LIST_DIR}/z80asm.c
)

target_include_directories(z80asm INTERFACE
  ${CMAKE_CURRENT_LIST_DIR}/include
)
if(Z80UTIL_STANDALONE)
  target_include_directories(z80asm INTERFACE
    ${CMAKE_CURRENT_LIST_DIR}/../ext_include
  )
endif()

# Link in the Modules/Libraries for the library
target_link_libraries(z80asm INTERFACE
  slre
  z80stmts
)


# Library: Z80 Disassembler (obj only)
#
add_library(z80dasm INTERFACE)

target_sources(z80dasm INTERFACE
  ${CMAKE_CURRENT_LIST_DIR}/z80disasm.c
)

target_include_directories(z80dasm INTERFACE
  ${CMAKE_CURRENT_LIST_DIR}/include
)

# Link in the Modules/Libraries for the library
target_link_libraries(z80dasm INTERFACE
  z80stmts
)

# Library: Z80 Statements (obj only)
#
add_library(z80stmts INTERFACE)

target_sources(z80stmts INTERFACE
  ${CMAKE_CURRENT_LIST_DIR}/z80stmts.c
)

target_include_directories(z80dasm INTERFACE
  ${CMAKE_CURRENT_LIST_DIR}
)

# Link in the Modules/Libraries for the library
target_link_libraries(z80dasm INTERFACE
)
