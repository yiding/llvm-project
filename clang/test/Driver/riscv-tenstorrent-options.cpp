// Options of Tenstorrent's GCC, as tt-metal uses them.

// They are accepted without a warning.
// RUN: %clangxx --target=riscv32-unknown-elf -mcpu=tt-bh -### -Werror -c %s \
// RUN:   -mtt-optimize-extend -mno-tt-optimize-extend -mno-tt-optimize-hll \
// RUN:   -mno-tt-tensix-optimize-replay -mno-tt-tensix-optimize-combine \
// RUN:   -mno-tt-tensix-optimize-cc -mno-tt-tensix-optimize-dce \
// RUN:   -mtt-tensix-replay-buffer-size=16 -mno-tt-fix-whbhebreak \
// RUN:   --param=min-pagesize=0 -flto-partition=one -fdump-rtl-all \
// RUN:   -fdump-tree-original -Winvalid-pch -Wno-error=invalid-pch 2>&1 \
// RUN:   | FileCheck --check-prefix=IGNORED %s
// IGNORED: "-cc1"
// IGNORED-NOT: "-mno-tt-
// IGNORED-NOT: min-pagesize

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
