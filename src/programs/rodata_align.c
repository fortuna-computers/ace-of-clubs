// Linked into every program by main/rom.cmake; not part of the firmware
// (src/programs/ holds what programs are built with, not programs).
//
// elf_loader 2.1.0 rounds .text's size up to whole words and maps those bytes
// as code. When .text ends unaligned, the first bytes of the .rodata right
// after it (a string literal, say) are then read through the instruction
// bus, which only allows word reads: strlen() on them crashes the board
// (LoadStoreError). One word-aligned constant makes the linker align the
// whole .rodata to 4, so it never shares a word with .text.
// Exported (default visibility), so --gc-sections keeps it.
__attribute__((visibility("default"))) const int program_rodata_align = 1;
