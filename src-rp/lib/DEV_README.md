# Library Module Notes

The 'shell' and 'Csmap' are actually Git Sub-Modules. The other directories are copied from repos for various reasons.

## z80dasm - Z80 Disassembler

The Z80 Disassembler is from the repo: https://github.com/AESilky/z80util.git

However, including it as a Sub-Module includes a lot of overhead, when only 3 files are really needed, and the repo is very stable and therefore rarely changes.

