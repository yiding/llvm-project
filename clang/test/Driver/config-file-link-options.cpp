// RUN: rm -rf %t && mkdir %t && echo > %t/a.h && touch %t/a.o
// Linker options in a configuration file don't stand in the way of precompiling a header.
// RUN: echo '$-Wl,--relax-gp' > %t/a.cfg
// RUN: %clangxx --target=riscv32-unknown-elf --config=%t/a.cfg -### -x c++-header %t/a.h -o %t/a.pch 2>&1 \
// RUN:   | FileCheck --check-prefix=PCH %s
// RUN: %clangxx --target=riscv32-unknown-elf --config=%t/a.cfg -### %t/a.o 2>&1 | FileCheck --check-prefix=LINK %s
// PCH-NOT: error:
// PCH: "-emit-pch"
// PCH-NOT: "--relax-gp"
// LINK: "--relax-gp"
