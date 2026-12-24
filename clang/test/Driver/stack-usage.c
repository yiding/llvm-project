// The frame size is checked where the code is generated.
// RUN: %clang --target=riscv32-unknown-elf -### -c %s -Werror=stack-usage=1912 2>&1 \
// RUN:   | FileCheck --check-prefix=STACK %s
// RUN: %clang --target=riscv32-unknown-elf -### -c %s -Wstack-usage=1912 2>&1 \
// RUN:   | FileCheck --check-prefix=STACK-WARN %s
// STACK: "-fwarn-stack-size=1912"
// STACK: "-Werror=frame-larger-than"
// STACK-WARN: "-fwarn-stack-size=1912"
// STACK-WARN-NOT: "-Werror=frame-larger-than"
// RUN: touch %t.o
// RUN: %clang --target=riscv32-unknown-elf -### %t.o -fuse-ld=lld -flto=1 -Werror=stack-usage=1912 2>&1 \
// RUN:   | FileCheck --check-prefix=STACK-LTO %s
// RUN: %clang --target=riscv32-unknown-elf -### %t.o -fuse-ld=lld -flto=1 2>&1 \
// RUN:   | FileCheck --check-prefix=NO-STACK-LTO %s
// STACK-LTO: "--fatal-warnings"
// NO-STACK-LTO-NOT: "--fatal-warnings"
