// Options of Tenstorrent's GCC, as tt-metal uses them.

// They are accepted without a warning.
// RUN: %clangxx --target=riscv32-unknown-elf -mcpu=tt-bh -### -Werror -c %s \
// RUN:   -mtt-optimize-extend -mno-tt-optimize-extend -mno-tt-optimize-hll \
// RUN:   -mno-tt-tensix-optimize-combine \
// RUN:   -mno-tt-tensix-optimize-cc -mno-tt-tensix-optimize-dce \
// RUN:   -mno-tt-fix-whbhebreak \
// RUN:   --param=min-pagesize=0 -flto-partition=one -fdump-rtl-all \
// RUN:   -fdump-tree-original -Winvalid-pch -Wno-error=invalid-pch 2>&1 \
// RUN:   | FileCheck --check-prefix=IGNORED %s
// IGNORED: "-cc1"
// IGNORED-NOT: "-mno-tt-
// IGNORED-NOT: min-pagesize

// The use of the replay buffer can be limited.
// RUN: %clangxx --target=riscv32-unknown-elf -mcpu=tt-bh-tensix -### -Werror -c %s \
// RUN:   -mno-tt-tensix-optimize-replay -mtt-tensix-replay-buffer-size=8 2>&1 \
// RUN:   | FileCheck --check-prefix=REPLAY-OFF %s
// RUN: %clangxx --target=riscv32-unknown-elf -mcpu=tt-bh-tensix -### -Werror -c %s \
// RUN:   -mno-tt-tensix-optimize-replay -mtt-tensix-optimize-replay \
// RUN:   -mtt-tensix-replay-buffer-size=8 2>&1 | FileCheck --check-prefix=REPLAY-8 %s
// RUN: %clangxx --target=riscv32-unknown-elf -mcpu=tt-bh-tensix -### -Werror -c %s \
// RUN:   -mtt-tensix-optimize-replay 2>&1 | FileCheck --check-prefix=REPLAY-DEFAULT %s
// RUN: not %clangxx --target=riscv32-unknown-elf -### -c %s \
// RUN:   -mtt-tensix-replay-buffer-size=33 2>&1 | FileCheck --check-prefix=REPLAY-33 %s
// -mno-tt-tensix-optimize-replay also wins over a size that comes first or from a
// configuration file.
// RUN: echo "-mtt-tensix-replay-buffer-size=32" > %t.cfg
// RUN: %clangxx --config=%t.cfg --target=riscv32-unknown-elf -mcpu=tt-bh-tensix -### \
// RUN:   -Werror -c %s 2>&1 | FileCheck --check-prefix=REPLAY-32 %s
// RUN: %clangxx --config=%t.cfg --target=riscv32-unknown-elf -mcpu=tt-bh-tensix -### \
// RUN:   -Werror -c %s -mno-tt-tensix-optimize-replay 2>&1 \
// RUN:   | FileCheck --check-prefixes=REPLAY-OFF,REPLAY-NOT-32 %s
// REPLAY-32: "-mtt-tensix-replay-buffer-size=32"
// REPLAY-NOT-32-NOT: "-mtt-tensix-replay-buffer-size=32"
// REPLAY-OFF: "-mtt-tensix-replay-buffer-size=0"
// REPLAY-OFF-NOT: "-mtt-tensix-replay-buffer-size=8"
// REPLAY-8-NOT: "-mtt-tensix-replay-buffer-size=0"
// REPLAY-8: "-mtt-tensix-replay-buffer-size=8"
// REPLAY-DEFAULT: "-cc1"
// REPLAY-DEFAULT-NOT: replay
// REPLAY-33: error: invalid value '33' in '-mtt-tensix-replay-buffer-size='

// Variables can be outside of the local data RAM.
// RUN: %clangxx --target=riscv32-unknown-elf -mcpu=tt-bh -### -Werror -c %s \
// RUN:   -mno-tt-local-variables 2>&1 | FileCheck --check-prefix=VARIABLES-OFF %s
// RUN: %clangxx --target=riscv32-unknown-elf -mcpu=tt-bh -### -Werror -c %s \
// RUN:   -mno-tt-local-variables -mtt-local-variables 2>&1 \
// RUN:   | FileCheck --check-prefix=VARIABLES-DEFAULT %s
// VARIABLES-OFF: "-mno-tt-local-variables"
// VARIABLES-DEFAULT: "-cc1"
// VARIABLES-DEFAULT-NOT: tt-local-variables

// RUN: not %clangxx --target=riscv32-unknown-elf -### -Werror -c %s --param=other=0 2>&1 \
// RUN:   | FileCheck --check-prefix=PARAM %s
// PARAM: argument unused during compilation: '--param=other=0'

// RUN: %clangxx --target=riscv32-unknown-elf -### -c %s -ftt-nttp -ftt-constinit \
// RUN:   -ftt-consteval -ftt-no-dyninit 2>&1 \
// RUN:   | FileCheck --check-prefix=FORWARDED %s
// FORWARDED: "-ftt-nttp"
// FORWARDED-SAME: "-ftt-constinit"
// FORWARDED-SAME: "-ftt-consteval"
// FORWARDED-SAME: "-ftt-no-dyninit"

// The number after -flto= is one of jobs.
// RUN: %clangxx --target=riscv32-unknown-elf -### -c %s -flto=1 2>&1 | FileCheck --check-prefix=LTO %s
// LTO: "-flto=full"

// -Wno-error=invalid-pch is about a precompiled header of another compiler.
// RUN: rm -rf %t && mkdir %t && echo > %t/a.h && echo > %t/a.h.gch
// RUN: %clangxx --target=riscv32-unknown-elf -### -c %s -include %t/a.h -Werror \
// RUN:   -Wno-error=invalid-pch 2>&1 | FileCheck --check-prefix=GCH-WARN %s
// RUN: not %clangxx --target=riscv32-unknown-elf -### -c %s -include %t/a.h -Werror 2>&1 \
// RUN:   | FileCheck --check-prefix=GCH-ERROR %s
// GCH-WARN: warning: precompiled header '{{.*}}a.h.gch' was ignored
// GCH-ERROR: error: precompiled header '{{.*}}a.h.gch' was ignored
