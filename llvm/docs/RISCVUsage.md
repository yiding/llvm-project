# User Guide for RISC-V Target

## Introduction

The RISC-V target provides code generation for processors implementing
supported variations of the RISC-V specification. It lives in the
`llvm/lib/Target/RISCV` directory.

## Specification Documents

There have been a number of revisions to the RISC-V specifications. LLVM aims
to implement the most recent ratified version of the standard RISC-V base ISAs
and ISA extensions with pragmatic variances. The most recent specification can
be found at: <https://github.com/riscv/riscv-isa-manual/releases/>.

[The official RISC-V International specification page](https://riscv.org/technical/specifications/). is also worth checking, but
tends to significantly lag the specifications linked above. Make sure to check
the [wiki for not yet integrated extensions](https://wiki.riscv.org/display/HOME/Recently+Ratified+Extensions) and note
that in addition, we sometimes carry support for extensions that have not yet
been ratified (these will be marked as experimental - see below) and support
various vendor-specific extensions (see below).

The current known variances from the specification are:

- Unconditionally allowing instructions from zifencei, zicsr, zicntr, and
  zihpm without gating them on the extensions being enabled. Previous
  revisions of the specification included these instructions in the base
  ISA, and we preserve this behavior to avoid breaking existing code. If
  a future revision of the specification reuses these opcodes for other
  extensions, we may need to reevaluate this choice, and thus recommend
  users migrate build systems so as not to rely on this.
- Allowing CSRs to be named without gating on specific extensions. This
  applies to all CSR names, not just those in zicsr, zicntr, and zihpm.
- The ordering of `z*`, `s*`, and `x*` prefixed extension names is not
  enforced in user-specified ISA naming strings (e.g. `-march`).

We are actively deciding not to support multiple specification revisions
at this time. We acknowledge a likely future need, but actively defer the
decisions making around handling this until we have a concrete example of
real hardware having shipped and an incompatible change to the
specification made afterwards.

## Base ISAs

The specification defines five base instruction sets: RV32I, RV32E, RV64I,
RV64E, and RV128I. Currently, LLVM fully supports RV32I, and RV64I. RV32E and
RV64E are supported by the assembly-based tools only. RV128I is not supported.

To specify the target triple:

:::{table} RISC-V Architectures
| Architecture | Description |
| ------------ | ----------- |
| `riscv32` | RISC-V with XLEN=32 (i.e. RV32I or RV32E) |
| `riscv64` | RISC-V with XLEN=64 (i.e. RV64I or RV64E) |

:::

To select an E variant ISA (e.g. RV32E instead of RV32I), use the base
architecture string (e.g. `riscv32`) with the extension `e`.

## Profiles

Supported profile names can be passed using `-march` instead of a standard
ISA naming string. Currently supported profiles:

- `rvi20u32`
- `rvi20u64`
- `rva20u64`
- `rva20s64`
- `rva22u64`
- `rva22s64`
- `rva23u64`
- `rva23s64`
- `rva23p1s64`
- `rvb23u64`
- `rvb23s64`
- `rvb23p1s64`

Note that you can also append additional extension names to be enabled, e.g.
`rva20u64_zicond` will enable the `zicond` extension in addition to those
in the `rva20u64` profile.

Profiles that are not yet ratified cannot be used unless
`-menable-experimental-extensions` (or equivalent for other tools) is
specified. This applies to the following profiles:

- `rvm23u32`

The `rva23p1s64` and `rvb23p1s64` profiles enable the same mandatory extensions
as `rva23s64` and `rvb23s64`, respectively. Their additional optional extensions
must be requested explicitly, for example
`-march=rva23p1s64_ssctr`.

(riscv-extensions)=

## Ratified Extensions

The following table provides a status summary for extensions which have been
ratified and thus have finalized specifications. When relevant, detailed notes
on support follow.

:::{table} Ratified Extensions by Status
| Extension | Status |
| --- | --- |
| `A` | Supported |
| `B` | Supported |
| `C` | Supported |
| `D` | Supported |
| `F` | Supported |
| `E` | Supported ([See note](#riscv-rve-note)) |
| `H` | Assembly Support |
| `M` | Supported |
| `Q` | Assembly Support |
| `Sdext` | Assembly Support ([See note](#riscv-debug-specification-note)) |
| `Sdtrig` | Assembly Support ([See note](#riscv-debug-specification-note)) |
| `Sha` | Supported |
| `Shcounterenw` | Assembly Support ([See note](#riscv-profiles-extensions-note)) |
| `Shgatpa` | Assembly Support ([See note](#riscv-profiles-extensions-note)) |
| `Shlcofideleg` | Supported |
| `Shtvala` | Assembly Support ([See note](#riscv-profiles-extensions-note)) |
| `Shvsatpa` | Assembly Support ([See note](#riscv-profiles-extensions-note)) |
| `Shvstvala` | Assembly Support ([See note](#riscv-profiles-extensions-note)) |
| `Shvstvecd` | Assembly Support ([See note](#riscv-profiles-extensions-note)) |
| `Smaia` | Supported |
| `Smcdeleg` | Supported |
| `Smcntrpmf` | Supported |
| `Smcsrind` | Supported |
| `Smctr` | Assembly Support |
| `Smdbltrp` | Supported |
| `Smepmp` | Supported |
| `Smmpm` | Supported |
| `Smnpm` | Supported |
| `Smpmpdeleg` | Supported |
| `Smrnmi` | Supported |
| `Smstateen` | Assembly Support |
| `Ssaia` | Supported |
| `Ssccfg` | Supported |
| `Ssccptr` | Assembly Support ([See note](#riscv-profiles-extensions-note)) |
| `Sscofpmf` | Assembly Support |
| `Sscounterenw` | Assembly Support ([See note](#riscv-profiles-extensions-note)) |
| `Sscsrind` | Supported |
| `Ssctr` | Assembly Support |
| `Ssdbltrp` | Supported |
| `Ssnpm` | Supported |
| `Sspm` | Supported |
| `Sspmp` | Supported |
| `Sspmpen` | Supported |
| `Ssqosid` | Assembly Support |
| `Ssstateen` | Assembly Support ([See note](#riscv-profiles-extensions-note)) |
| `Ssstrict` | Assembly Support ([See note](#riscv-profiles-extensions-note)) |
| `Sstc` | Assembly Support |
| `Sstvala` | Assembly Support ([See note](#riscv-profiles-extensions-note)) |
| `Sstvecd` | Assembly Support ([See note](#riscv-profiles-extensions-note)) |
| `Ssu64xl` | Assembly Support ([See note](#riscv-profiles-extensions-note)) |
| `Supm` | Supported |
| `Svade` | Assembly Support ([See note](#riscv-profiles-extensions-note)) |
| `Svadu` | Assembly Support |
| `Svbare` | Assembly Support ([See note](#riscv-profiles-extensions-note)) |
| `Svinval` | Assembly Support |
| `Svnapot` | Assembly Support |
| `Svpbmt` | Supported |
| `Svrsw60t59b` | Supported |
| `Svvptc` | Supported |
| `V` | Supported |
| `Za128rs` | Supported ([See note](#riscv-profiles-extensions-note)) |
| `Za64rs` | Supported ([See note](#riscv-profiles-extensions-note)) |
| `Zaamo` | Assembly Support |
| `Zabha` | Supported |
| `Zacas` | Supported ([See note](#riscv-zacas-note)) |
| `Zalasr` | Supported |
| `Zalrsc` | Supported ([See note](#riscv-zalrsc-note)) |
| `Zama16b` | Supported ([See note](#riscv-profiles-extensions-note)) |
| `Zawrs` | Assembly Support |
| `Zba` | Supported |
| `Zbb` | Supported |
| `Zbc` | Supported |
| `Zbkb` | Supported ([See note](#riscv-scalar-crypto-note1)) |
| `Zbkc` | Supported |
| `Zbkx` | Supported ([See note](#riscv-scalar-crypto-note1)) |
| `Zbs` | Supported |
| `Zca` | Supported |
| `Zcb` | Supported |
| `Zcd` | Supported |
| `Zcf` | Supported |
| `Zclsd` | Assembly Support |
| `Zcmop` | Supported |
| `Zcmp` | Supported |
| `Zcmt` | Assembly Support |
| `Zdinx` | Supported |
| `Zfa` | Supported |
| `Zfbfmin` | Supported |
| `Zfh` | Supported |
| `Zfhmin` | Supported |
| `Zfinx` | Supported |
| `Zhinx` | Supported |
| `Zhinxmin` | Supported |
| `Zibi` | Supported ([See note](#riscv-zibi-note)) |
| `Zic64b` | Supported ([See note](#riscv-profiles-extensions-note)) |
| `Zicbom` | Assembly Support |
| `Zicbop` | Supported |
| `Zicboz` | Assembly Support |
| `Ziccamoa` | Supported ([See note](#riscv-profiles-extensions-note)) |
| `Ziccamoc` | Supported ([See note](#riscv-profiles-extensions-note)) |
| `Ziccid` | Supported |
| `Ziccif` | Supported ([See note](#riscv-profiles-extensions-note)) |
| `Zicclsm` | Supported ([See note](#riscv-profiles-extensions-note)) |
| `Ziccrse` | Supported ([See note](#riscv-profiles-extensions-note)) |
| `Zicntr` | ([See Note](#riscv-i2p1-note)) |
| `Zicond` | Supported |
| `Zicsr` | ([See Note](#riscv-i2p1-note)) |
| `Zifencei` | ([See Note](#riscv-i2p1-note)) |
| `Zihintntl` | Supported |
| `Zihintpause` | Assembly Support |
| `Zihpm` | ([See Note](#riscv-i2p1-note)) |
| `Zilsd` | Supported |
| `Zimop` | Supported |
| `Zkn` | Supported |
| `Zknd` | Supported ([See note](#riscv-scalar-crypto-note2)) |
| `Zkne` | Supported ([See note](#riscv-scalar-crypto-note2)) |
| `Zknh` | Supported ([See note](#riscv-scalar-crypto-note2)) |
| `Zksed` | Supported ([See note](#riscv-scalar-crypto-note2)) |
| `Zksh` | Supported ([See note](#riscv-scalar-crypto-note2)) |
| `Zk` | Supported |
| `Zkr` | Supported |
| `Zks` | Supported |
| `Zkt` | Supported |
| `Zmmul` | Supported |
| `Ztso` | Supported |
| `Zvbb` | Supported |
| `Zvbc` | Supported ([See note](#riscv-vector-crypto-note)) |
| `Zve32x` | ([Partially](#riscv-vlen-32-note)) Supported |
| `Zve32f` | ([Partially](#riscv-vlen-32-note)) Supported |
| `Zve64x` | Supported |
| `Zve64f` | Supported |
| `Zve64d` | Supported |
| `Zvfbfa` | Assembly Support |
| `Zvfbfmin` | Supported |
| `Zvfbfwma` | Supported |
| `Zvfh` | Supported |
| `Zvfhmin` | Supported |
| `Zvkb` | Supported |
| `Zvkg` | Supported ([See note](#riscv-vector-crypto-note)) |
| `Zvkn` | Supported ([See note](#riscv-vector-crypto-note)) |
| `Zvknc` | Supported ([See note](#riscv-vector-crypto-note)) |
| `Zvkned` | Supported ([See note](#riscv-vector-crypto-note)) |
| `Zvkng` | Supported ([See note](#riscv-vector-crypto-note)) |
| `Zvknha` | Supported ([See note](#riscv-vector-crypto-note)) |
| `Zvknhb` | Supported ([See note](#riscv-vector-crypto-note)) |
| `Zvks` | Supported ([See note](#riscv-vector-crypto-note)) |
| `Zvksc` | Supported ([See note](#riscv-vector-crypto-note)) |
| `Zvksed` | Supported ([See note](#riscv-vector-crypto-note)) |
| `Zvksg` | Supported ([See note](#riscv-vector-crypto-note)) |
| `Zvksh` | Supported ([See note](#riscv-vector-crypto-note)) |
| `Zvkt` | Supported |
| `Zvl32b` | ([Partially](#riscv-vlen-32-note)) Supported |
| `Zvl64b` | Supported |
| `Zvl128b` | Supported |
| `Zvl256b` | Supported |
| `Zvl512b` | Supported |
| `Zvl1024b` | Supported |
| `Zvl2048b` | Supported |
| `Zvl4096b` | Supported |
| `Zvl8192b` | Supported |
| `Zvl16384b` | Supported |
| `Zvl32768b` | Supported |
| `Zvl65536b` | Supported |

:::

Assembly Support

: LLVM supports the associated instructions in assembly. All assembly related tools (e.g. assembler, disassembler, llvm-objdump, etc..) are supported. Compiler and linker will accept extension names, and linked binaries will contain appropriate ELF flags and attributes to reflect use of named extension.

Supported

: Fully supported by the compiler. This includes everything in Assembly Support, along with - if relevant - C language intrinsics for the instructions and pattern matching by the compiler to recognize idiomatic patterns which can be lowered to the associated instructions.

(riscv-rve-note)=

`E`

: LLVM support for RV32E with the `ilp32e` ABI and RV64E with the `lp64e` ABI is experimental.
  As in GCC, a variadic argument twice the width of an integer register can start in an odd-numbered argument register such as `a1`.
  When passed entirely on the stack, arguments of this size are aligned to 4 bytes for `ilp32e` and 8 bytes for `lp64e`.
  LLVM 24 introduced this behavior for `__int128` arguments in the `lp64e` ABI.

(riscv-scalar-crypto-note1)=

`Zbkb`, `Zbkx`

: Pattern matching support for these instructions is incomplete.

(riscv-scalar-crypto-note2)=

`Zknd`, `Zkne`, `Zknh`, `Zksed`, `Zksh`

: No pattern matching exists. As a result, these instructions can only be used from assembler or via intrinsic calls.

(riscv-vector-crypto-note)=

`Zvbc`, `Zvkg`, `Zvkn`, `Zvknc`, `Zvkned`, `Zvkng`, `Zvknha`, `Zvknhb`, `Zvks`, `Zvks`, `Zvks`, `Zvksc`, `Zvksed`, `Zvksg`, `Zvksh`.

: No pattern matching exists. As a result, these instructions can only be used from assembler or via intrinsic calls.

(riscv-vlen-32-note)=

`Zve32x`, `Zve32f`, `Zvl32b`

: LLVM currently assumes a minimum VLEN (vector register width) of 64 bits during compilation, and as a result `Zve32x` and `Zve32f` are supported only for VLEN>=64. Assembly support doesn't have this restriction.

(riscv-i2p1-note)=

`Zicntr`, `Zicsr`, `Zifencei`, `Zihpm`

: Between versions 2.0 and 2.1 of the base I specification, a backwards incompatible change was made to remove selected instructions and CSRs from the base ISA. These instructions were grouped into a set of new extensions, but were no longer required by the base ISA. This change is partially described in "Preface to Document Version 20190608-Base-Ratified" from the specification document (the `zicntr` and `zihpm` bits are not mentioned). LLVM currently implements version 2.1 of the base specification. To maintain compatibility, instructions from these extensions are accepted without being in the `-march` string. LLVM also allows the explicit specification of the extensions in an `-march` string.

(riscv-profiles-extensions-note)=

`Za128rs`, `Za64rs`, `Zama16b`, `Zic64b`, `Ziccamoa`, `Ziccamoc`, `Ziccif`, `Zicclsm`, `Ziccrse`, `Shcounterenvw`, `Shgatpa`, `Shtvala`, `Shvsatpa`, `Shvstvala`, `Shvstvecd`, `Ssccptr`, `Sscounterenw`, `Ssstateen`, `Ssstrict`, `Sstvala`, `Sstvecd`, `Ssu64xl`, `Svade`, `Svbare`

: These extensions are defined as part of the [RISC-V Profiles specification](https://github.com/riscv/riscv-profiles/releases/tag/v1.0). They do not introduce any new features themselves, but instead describe existing hardware features.

(riscv-debug-specification-note)=

`Sdext`, `Sdtrig` [The RISC-V Debug Specification](https://github.com/riscv/riscv-debug-spec/releases/download/1.0/riscv-debug-specification.pdf).

(riscv-zacas-note)=

`Zacas`

: The compiler will not generate amocas.d on RV32 or amocas.q on RV64 due to ABI compatibility. These can only be used in the assembler.

(riscv-zalrsc-note)=

`Zalrsc`

: When `Zalrsc` is enabled and `Zaamo` is absent, LLVM can lower atomic
  read-modify-write operations such as fetch-add to load-reserved/store-conditional
  loops.

(riscv-zibi-note)=

`Zibi`

: LLVM implements the [1.0 release specification](https://github.com/riscv/zibi/releases/tag/v1.0).

## Atomics ABIs

At the time of writing there are three atomics mappings (ABIs) [defined for RISC-V](https://github.com/riscv-non-isa/riscv-elf-psabi-doc/blob/master/riscv-elf.adoc#tag_riscv_atomic_abi-14-uleb128version). As of LLVM 19, LLVM defaults to "A6S", which is compatible with both the original "A6" and the future "A7" ABI. See [the psABI atomics document](https://github.com/riscv-non-isa/riscv-elf-psabi-doc/blob/master/riscv-atomic.adoc) for more information on these mappings.

Note that although the "A6S" mapping is used, the ELF attribute recording the mapping isn't currently emitted by default due to a bug causing a crash in older versions of binutils when processing files containing this attribute.

## Experimental Extensions

LLVM supports (to various degrees) a number of experimental extensions. All experimental extensions have `experimental-` as a prefix. There is explicitly no compatibility promised between versions of the toolchain, and regular users are strongly advised *not* to make use of experimental extensions before they reach ratification.

The primary goal of experimental support is to assist in the process of ratification by providing an existence proof of an implementation, and simplifying efforts to validate the value of a proposed extension against large code bases. Experimental extensions are expected to either transition to ratified status, or be eventually removed. The decision on whether to accept an experimental extension is currently done on an entirely case by case basis; if you want to propose one, attending the bi-weekly RISC-V sync-up call is strongly advised.

`experimental-p`

: LLVM implements the [0.21 draft specification](https://github.com/riscv/riscv-p-spec/blob/master/P-ext-proposal.adoc).

`experimental-zicfilp`, `experimental-zicfiss`

: LLVM implements the [1.0 release specification](https://github.com/riscv/riscv-cfi/releases/tag/v1.0).

`experimental-smcsps`, `experimental-sscsps`, `experimental-smijt`, `experimental-ssijt`, `experimental-smehv`, `experimental-ssehv`, `experimental-smip`, `experimental-ssip`, `experimental-smidctrl`, `experimental-ssidctrl`, `experimental-smnip`, `experimental-ssnip`

: LLVM implements the [0.21 release specification](https://github.com/riscv/riscv-fast-interrupt/releases/tag/v0.21).

`experimental-zvbc32e`, `experimental-zvkgs`

: LLVM implements the [0.7 release specification](https://github.com/user-attachments/files/16450464/riscv-crypto-spec-vector-extra_v0.0.7.pdf).

`experimental-svukte`

: LLVM implements the [1.0 draft specification](https://github.com/riscv/riscv-isa-manual/pull/1564).

`experimental-zvdot4a8i`

: LLVM implements the [0.1 draft specification](https://github.com/riscv/riscv-isa-manual/pull/2576).

`experimental-zvqwdota8i`, `experimental-zvqwdota16i`, `experimental-zvfwdota16bf`, `experimental-zvfqwdota8f`

: LLVM implements the [0.2 draft specification](https://github.com/aswaterman/riscv-misc/blob/main/isa/ldot-bdot/ldot-bdot.adoc).

`experimental-smpmpmt`

: LLVM implements the [0.6 draft specification](https://github.com/riscv/riscv-isa-manual/blob/smpmpmt/src/smpmpmt.adoc).

`experimental-smwid`, `experimental-smlwid`, `experimental-smlwidlist`, `experimental-smwiddeleg`, `experimental-sswid`

: LLVM implements the [0.9 draft specification](https://github.com/riscv/riscv-worlds/releases/tag/riscv-isa-release-8f4e2b0-2026-08-12).

`experimental-zvabd`

: LLVM implements the [0.9 draft specification](https://github.com/riscv/integer-vector-absolute-difference/releases/tag/v0.9).

`experimental-zvzip`

: LLVM implements the [0.3 draft specification](https://github.com/riscv/riscv-isa-manual/pull/3233).

`experimental-zvvfmm`

: LLVM implements the [0.1 draft specification](https://github.com/riscv/integrated-matrix-extension/releases/tag/riscv-isa-release-71c48b9-2026-05-17).

`experimental-zvvmm`

: LLVM implements the [0.1 draft specification](https://github.com/riscv/integrated-matrix-extension/releases/tag/riscv-isa-release-71c48b9-2026-05-17).

`experimental-zvvmtls`

: LLVM implements the [0.1 draft specification](https://github.com/riscv/integrated-matrix-extension/releases/tag/riscv-isa-release-71c48b9-2026-05-17).

`experimental-zvvmttls`

: LLVM implements the [0.1 draft specification](https://github.com/riscv/integrated-matrix-extension/releases/tag/riscv-isa-release-71c48b9-2026-05-17).

`experimental-zvqwbdota8i`, `experimental-zvqwbdota16i`, `experimental-zvfqwbdota8f`, `experimental-zvfwbdota16bf`, `experimental-zvfbdota32f`

: LLVM implements the [0.2 draft specification](https://github.com/aswaterman/riscv-misc/blob/main/isa/ldot-bdot/ldot-bdot.adoc).

`experimental-zilx`

: LLVM implements the [0.1 draft specification](https://github.com/riscv/riscv-zilx).

`experimental-zvfofp8min`

: LLVM implements the [0.9 draft specification](https://github.com/riscv/riscv-isa-manual/pull/2979).

To use an experimental extension from `clang`, you must add `-menable-experimental-extensions` to the command line, and specify the exact version of the experimental extension you are using. To use an experimental extension with LLVM's internal developer tools (e.g. `llc`, `llvm-objdump`, `llvm-mc`), you must prefix the extension name with `experimental-`. Note that you don't need to specify the version with internal tools, and shouldn't include the `experimental-` prefix with `clang`.

## Vendor Extensions

Vendor extensions are extensions which are not standardized by RISC-V International, and are instead defined by a hardware vendor. The term vendor extension roughly parallels the definition of a `non-standard` extension from Section 1.3 of the Volume I: RISC-V Unprivileged ISA specification. In particular, we expect to eventually accept both `custom` extensions and `non-conforming` extensions.

Inclusion of a vendor extension will be considered on a case by case basis. All proposals should be brought to the bi-weekly RISC-V sync calls for discussion. For a general idea of the factors likely to be considered, please see the [Clang documentation](https://clang.llvm.org/get_involved.html).

It is our intention to follow the naming conventions described in [riscv-non-isa/riscv-toolchain-conventions](https://github.com/riscv-non-isa/riscv-toolchain-conventions#conventions-for-vendor-extensions). Exceptions to this naming will need to be strongly motivated.

The current vendor extensions supported are:

`XAIFET`

: LLVM implements [the AIFET (AI Foundry's ET) vendor-defined instructions specified in](https://github.com/aifoundry-org/et-man/blob/main/ET%20Programmer's%20Reference%20Manual.pdf) originally defined by Esperanto Technologies (and now under the AI Foundry non-profit). Instructions are prefixed with `aif.` as described in the specification.

`XTHeadBa`

: LLVM implements [the THeadBa (address-generation) vendor-defined instructions specified in](https://github.com/T-head-Semi/thead-extension-spec/releases/download/2.2.2/xthead-2023-01-30-2.2.2.pdf) by T-HEAD of Alibaba. Instructions are prefixed with `th.` as described in the specification.

`XTHeadBb`

: LLVM implements [the THeadBb (basic bit-manipulation) vendor-defined instructions specified in](https://github.com/T-head-Semi/thead-extension-spec/releases/download/2.2.2/xthead-2023-01-30-2.2.2.pdf) by T-HEAD of Alibaba. Instructions are prefixed with `th.` as described in the specification.

`XTHeadBs`

: LLVM implements [the THeadBs (single-bit operations) vendor-defined instructions specified in](https://github.com/T-head-Semi/thead-extension-spec/releases/download/2.2.2/xthead-2023-01-30-2.2.2.pdf) by T-HEAD of Alibaba. Instructions are prefixed with `th.` as described in the specification.

`XTHeadCondMov`

: LLVM implements [the THeadCondMov (conditional move) vendor-defined instructions specified in](https://github.com/T-head-Semi/thead-extension-spec/releases/download/2.2.2/xthead-2023-01-30-2.2.2.pdf) by T-HEAD of Alibaba. Instructions are prefixed with `th.` as described in the specification.

`XTHeadCmo`

: LLVM implements [the THeadCmo (cache management operations) vendor-defined instructions specified in](https://github.com/T-head-Semi/thead-extension-spec/releases/download/2.2.2/xthead-2023-01-30-2.2.2.pdf) by T-HEAD of Alibaba. Instructions are prefixed with `th.` as described in the specification.

`XTHeadFMemIdx`

: LLVM implements [the THeadFMemIdx (indexed memory operations for floating point) vendor-defined instructions specified in](https://github.com/T-head-Semi/thead-extension-spec/releases/download/2.2.2/xthead-2023-01-30-2.2.2.pdf) by T-HEAD of Alibaba. Instructions are prefixed with `th.` as described in the specification.

`XTheadMac`

: LLVM implements [the XTheadMac (multiply-accumulate instructions) vendor-defined instructions specified in](https://github.com/T-head-Semi/thead-extension-spec/releases/download/2.2.2/xthead-2023-01-30-2.2.2.pdf) by T-HEAD of Alibaba. Instructions are prefixed with `th.` as described in the specification.

`XTHeadMemIdx`

: LLVM implements [the THeadMemIdx (indexed memory operations) vendor-defined instructions specified in](https://github.com/T-head-Semi/thead-extension-spec/releases/download/2.2.2/xthead-2023-01-30-2.2.2.pdf) by T-HEAD of Alibaba. Instructions are prefixed with `th.` as described in the specification.

`XTHeadMemPair`

: LLVM implements [the THeadMemPair (two-GPR memory operations) vendor-defined instructions specified in](https://github.com/T-head-Semi/thead-extension-spec/releases/download/2.2.2/xthead-2023-01-30-2.2.2.pdf) by T-HEAD of Alibaba. Instructions are prefixed with `th.` as described in the specification.

`XTHeadSync`

: LLVM implements [the THeadSync (multi-core synchronization instructions) vendor-defined instructions specified in](https://github.com/T-head-Semi/thead-extension-spec/releases/download/2.2.2/xthead-2023-01-30-2.2.2.pdf) by T-HEAD of Alibaba. Instructions are prefixed with `th.` as described in the specification.

`XTHeadVdot`

: LLVM implements [version 1.0.0 of the THeadV-family custom instructions specification](https://github.com/T-head-Semi/thead-extension-spec/releases/download/2.2.0/xthead-2022-12-04-2.2.0.pdf) by T-HEAD of Alibaba. All instructions are prefixed with `th.` as described in the specification, and the riscv-toolchain-convention document linked above.

`Xsfmm*`

: LLVM implements [version 0.6 of the Xsfmm Family of Attached Matrix Extensions Specification](https://www.sifive.com/document-file/xsfmm-matrix-extensions-specification) by SiFive. All instructions are prefixed with `sf.` as described in the specification.

`XSfvcp`

: LLVM implements [version 1.1.0 of the SiFive Vector Coprocessor Interface (VCIX) Software Specification](https://sifive.cdn.prismic.io/sifive/Zn3m1R5LeNNTwnLS_vcix-spec-software-v1p1.pdf) by SiFive. All instructions are prefixed with `sf.vc.` as described in the specification, and the riscv-toolchain-convention document linked above.

`Xsfvfexp16e`, `Xsfvfbfexp16e`, and `Xsfvfexp32e`

: LLVM implements [version 0.5 of the Vector Exponential Extension Specification](https://www.sifive.com/document-file/exponential-function-instruction-xsfvfexp32e-xsfvf) by SiFive. All instructions are prefixed with `sf.` as described in the specification linked above.

`Xsfvfexpa` and `Xsfvfexpa64e`

: LLVM implements [version 0.2 of the Vector Exponential Approximation Extension Specification](https://www.sifive.com/document-file/exponential-approximation-instruction-xsfvfexpa-ex) by SiFive. All instructions are prefixed with `sf.` as described in the specification linked above.

`XSfvqmaccdod`, `XSfvqmaccqoq`

: LLVM implements [version 1.1.0 of the SiFive Int8 Matrix Multiplication Extensions Specification](https://sifive.cdn.prismic.io/sifive/1a2ad85b-d818-49f7-ba83-f51f1731edbe_int8-matmul-spec.pdf) by SiFive. All instructions are prefixed with `sf.` as described in the specification linked above.

`Xsfvfnrclipxfqf`

: LLVM implements [version 1.0.0 of the FP32-to-int8 Ranged Clip Instructions Extension Specification](https://sifive.cdn.prismic.io/sifive/0aacff47-f530-43dc-8446-5caa2260ece0_xsfvfnrclipxfqf-spec.pdf) by SiFive. All instructions are prefixed with `sf.` as described in the specification linked above.

`Xsfvfwmaccqqq`

: LLVM implements [version 1.0.0 of the Matrix Multiply Accumulate Instruction Extension Specification](https://sifive.cdn.prismic.io/sifive/c391d53e-ffcf-4091-82f6-c37bf3e883ed_xsfvfwmaccqqq-spec.pdf) by SiFive. All instructions are prefixed with `sf.` as described in the specification linked above.

`Xsfvfofp4min`

: LLVM implements the [0.1 draft specification](https://www.sifive.com/document-file/ofp4-conversion-instruction-xsfvfofp4min-extension) by SiFive.

`XCVbitmanip`

: LLVM implements [version 1.0.0 of the CORE-V Bit Manipulation custom instructions specification](https://github.com/openhwgroup/cv32e40p/blob/62bec66b36182215e18c9cf10f723567e23878e9/docs/source/instruction_set_extensions.rst) by OpenHW Group. All instructions are prefixed with `cv.` as described in the specification.

`XCVelw`

: LLVM implements [version 1.0.0 of the CORE-V Event load custom instructions specification](https://github.com/openhwgroup/cv32e40p/blob/master/docs/source/instruction_set_extensions.rst) by OpenHW Group. All instructions are prefixed with `cv.` as described in the specification. These instructions are only available for riscv32 at this time.

`XCVmac`

: LLVM implements [version 1.0.0 of the CORE-V Multiply-Accumulate (MAC) custom instructions specification](https://github.com/openhwgroup/cv32e40p/blob/4f024fe4b15a68b76615b0630c07a6745c620da7/docs/source/instruction_set_extensions.rst) by OpenHW Group. All instructions are prefixed with `cv.mac` as described in the specification. These instructions are only available for riscv32 at this time.

`XCVmem`

: LLVM implements [version 1.0.0 of the CORE-V Post-Increment load and stores custom instructions specification](https://github.com/openhwgroup/cv32e40p/blob/master/docs/source/instruction_set_extensions.rst) by OpenHW Group. All instructions are prefixed with `cv.` as described in the specification. These instructions are only available for riscv32 at this time.

`XCValu`

: LLVM implements [version 1.0.0 of the Core-V ALU custom instructions specification](https://github.com/openhwgroup/cv32e40p/blob/4f024fe4b15a68b76615b0630c07a6745c620da7/docs/source/instruction_set_extensions.rst) by Core-V. All instructions are prefixed with `cv.` as described in the specification. These instructions are only available for riscv32 at this time.

`XCVsimd`

: LLVM implements [version 1.0.0 of the CORE-V SIMD custom instructions specification](https://github.com/openhwgroup/cv32e40p/blob/cv32e40p_v1.3.2/docs/source/instruction_set_extensions.rst) by OpenHW Group. All instructions are prefixed with `cv.` as described in the specification.

`XCVbi`

: LLVM implements [version 1.0.0 of the CORE-V immediate branching custom instructions specification](https://github.com/openhwgroup/cv32e40p/blob/cv32e40p_v1.3.2/docs/source/instruction_set_extensions.rst) by OpenHW Group. All instructions are prefixed with `cv.` as described in the specification. These instructions are only available for riscv32 at this time.

`XSiFivecdiscarddlone`

: LLVM implements [the SiFive sf.cdiscard.d.l1 instruction](https://sifive.cdn.prismic.io/sifive/767804da-53b2-4893-97d5-b7c030ae0a94_s76mc_core_complex_manual_21G3.pdf) by SiFive.

`XSiFivecflushdlone`

: LLVM implements [the SiFive sf.cflush.d.l1 instruction](https://sifive.cdn.prismic.io/sifive/767804da-53b2-4893-97d5-b7c030ae0a94_s76mc_core_complex_manual_21G3.pdf) by SiFive.

`XSfcease`

: LLVM implements [the SiFive sf.cease instruction](https://sifive.cdn.prismic.io/sifive/767804da-53b2-4893-97d5-b7c030ae0a94_s76mc_core_complex_manual_21G3.pdf) by SiFive.

`Xwchc`

: LLVM implements `the custom compressed opcodes present in some QingKe cores` by WCH / Nanjing Qinheng Microelectronics. The vendor refers to these opcodes by the name "XW".

`experimental-Xqccmi`

: LLVM implements [version 0.2 of the Qualcomm 16-bit Instruction Lookup Table extension specification](https://github.com/qualcomm/riscv-unified-db/releases#release-Xqccmi-0.2.0) by Qualcomm. All instructions are prefixed with `qc.` as described in the specification.

`Xqccmp`

: LLVM implements [version 0.3 of the 16-bit Push/Pop instructions and double-moves extension specification](https://github.com/quic/riscv-unified-db/releases/tag/Xqccmp_extension-0.3.0) by Qualcomm. All instructions are prefixed with `qc.` as described in the specification.

`experimental-Xqccmt`

: LLVM implements [version 0.1 of the Qualcomm 16-bit Table Jump extension specification](https://github.com/riscv/riscv-unified-db/pull/1788) by Qualcomm. All instructions are prefixed with `qc.` as described in the specification.

`Xqci`

: LLVM implements [version 0.13 of the Qualcomm uC extension specification](https://github.com/quic/riscv-unified-db/releases/tag/Xqci-0.13.0) by Qualcomm. These instructions are only available for riscv32.

`Xqcia`

: LLVM implements [version 0.7 of the Qualcomm uC Arithmetic extension specification](https://github.com/quic/riscv-unified-db/releases/tag/Xqci-0.13.0) by Qualcomm. These instructions are only available for riscv32.

`Xqciac`

: LLVM implements [version 0.3 of the Qualcomm uC Load-Store Address Calculation extension specification](https://github.com/quic/riscv-unified-db/releases/tag/Xqci-0.13.0) by Qualcomm. These instructions are only available for riscv32.

`Xqcibi`

: LLVM implements [version 0.2 of the Qualcomm uC Branch Immediate extension specification](https://github.com/quic/riscv-unified-db/releases/tag/Xqci-0.13.0) by Qualcomm. These instructions are only available for riscv32.

`Xqcibm`

: LLVM implements [version 0.8 of the Qualcomm uC Bit Manipulation extension specification](https://github.com/quic/riscv-unified-db/releases/tag/Xqci-0.13.0) by Qualcomm. These instructions are only available for riscv32.

`Xqcicli`

: LLVM implements [version 0.3 of the Qualcomm uC Conditional Load Immediate extension specification](https://github.com/quic/riscv-unified-db/releases/tag/Xqci-0.13.0) by Qualcomm. These instructions are only available for riscv32.

`Xqcicm`

: LLVM implements [version 0.2 of the Qualcomm uC Conditional Move extension specification](https://github.com/quic/riscv-unified-db/releases/tag/Xqci-0.13.0) by Qualcomm. These instructions are only available for riscv32.

`Xqcics`

: LLVM implements [version 0.2 of the Qualcomm uC Conditional Select extension specification](https://github.com/quic/riscv-unified-db/releases/tag/Xqci-0.13.0) by Qualcomm. These instructions are only available for riscv32.

`Xqcicsr`

: LLVM implements [version 0.4 of the Qualcomm uC CSR extension specification](https://github.com/quic/riscv-unified-db/releases/tag/Xqci-0.13.0) by Qualcomm. These instructions are only available for riscv32.

`Xqciint`

: LLVM implements [version 0.10 of the Qualcomm uC Interrupts extension specification](https://github.com/quic/riscv-unified-db/releases/tag/Xqci-0.13.0) by Qualcomm. These instructions are only available for riscv32.

`Xqciio`

: LLVM implements [version 0.1 of the Qualcomm uC External Input Output extension specification](https://github.com/quic/riscv-unified-db/releases/tag/Xqci-0.13.0) by Qualcomm. These instructions are only available for riscv32.

`Xqcilb`

: LLVM implements [version 0.2 of the Qualcomm uC Long Branch extension specification](https://github.com/quic/riscv-unified-db/releases/tag/Xqci-0.13.0) by Qualcomm. These instructions are only available for riscv32.

`Xqcili`

: LLVM implements [version 0.2 of the Qualcomm uC Load Large Immediate extension specification](https://github.com/quic/riscv-unified-db/releases/tag/Xqci-0.13.0) by Qualcomm. These instructions are only available for riscv32.

`Xqcilia`

: LLVM implements [version 0.2 of the Qualcomm uC Large Immediate Arithmetic extension specification](https://github.com/quic/riscv-unified-db/releases/tag/Xqci-0.13.0) by Qualcomm. These instructions are only available for riscv32.

`Xqcilo`

: LLVM implements [version 0.3 of the Qualcomm uC Large Offset Load Store extension specification](https://github.com/quic/riscv-unified-db/releases/tag/Xqci-0.13.0) by Qualcomm. These instructions are only available for riscv32.

`Xqcilsm`

: LLVM implements [version 0.6 of the Qualcomm uC Load Store Multiple extension specification](https://github.com/quic/riscv-unified-db/releases/tag/Xqci-0.13.0) by Qualcomm. These instructions are only available for riscv32.

`Xqcisim`

: LLVM implements [version 0.2 of the Qualcomm uC Simulation Hint extension specification](https://github.com/quic/riscv-unified-db/releases/tag/Xqci-0.13.0) by Qualcomm. These instructions are only available for riscv32.

`Xqcisls`

: LLVM implements [version 0.2 of the Qualcomm uC Scaled Load Store extension specification](https://github.com/quic/riscv-unified-db/releases/tag/Xqci-0.13.0) by Qualcomm. These instructions are only available for riscv32.

`Xqcisync`

: LLVM implements [version 0.3 of the Qualcomm uC Sync Delay extension specification](https://github.com/quic/riscv-unified-db/releases/tag/Xqci-0.13.0) by Qualcomm. These instructions are only available for riscv32.

`Xmipscbop`

: LLVM implements MIPS prefetch extension [p8700 processor](https://mips.com/products/hardware/p8700/) by MIPS.

`Xmipscmov`

: LLVM implements conditional move for the [p8700 processor](https://mips.com/products/hardware/p8700/) by MIPS.

`Xmipslsp`

: LLVM implements load/store pair instructions for the [p8700 processor](https://mips.com/products/hardware/p8700/) by MIPS.

`XTTTensixBH`

: LLVM implements the [`.ttinsn` instruction](https://github.com/tenstorrent/tt-isa-documentation/blob/main/TensixTile/BabyRISCV/PushTensixInstruction.md) which pushes an instruction to the Tensix coprocessor in Tenstorrent Blackhole. It uses the encoding space of compressed instructions, so this is incompatible with `Zca`. See [Tensix Coprocessor Instructions](#tensix-coprocessor-instructions) for how to push instructions from LLVM IR. There is no support for individual Tensix instructions.

`XTTZbkb`

: LLVM implements the [additional bit manipulation instructions](https://github.com/tenstorrent/tt-isa-documentation/blob/main/TensixTile/BabyRISCV/InstructionSet.md#bit-manipulation) of the RISC-V cores in Tenstorrent Blackhole: `pack` and `brev8` from `Zbkb`, and `grevi` from version 0.94 of the draft bit manipulation extension. With `+avoid-grevi`, code generation only uses the forms of `grevi` that are also `brev8` and `rev8`, for simulators which do not implement the others.

`XAndesPerf`

: LLVM implements [version 5.0.0 of the Andes Performance Extension specification](https://github.com/andestech/andes-v5-isa/releases/download/ast-v5_4_0-release/AndeStar_V5_ISA_Spec_UM165-v1.5.08-20250317.pdf) by Andes Technology. All instructions are prefixed with `nds.` as described in the specification.

`XAndesBFHCvt`

: LLVM implements [version 5.0.0 of the Andes Scalar BFLOAT16 Conversion Extension specification](https://github.com/andestech/andes-v5-isa/releases/download/ast-v5_4_0-release/AndeStar_V5_ISA_Spec_UM165-v1.5.08-20250317.pdf) by Andes Technology. All instructions are prefixed with `nds.` as described in the specification.

`XAndesVBFHCvt`

: LLVM implements [version 5.0.0 of the Andes Vector BFLOAT16 Conversion Extension specification](https://github.com/andestech/andes-v5-isa/releases/download/ast-v5_4_0-release/AndeStar_V5_ISA_Spec_UM165-v1.5.08-20250317.pdf) by Andes Technology. All instructions are prefixed with `nds.` as described in the specification.

`XAndesVSINTH`

: LLVM implements [version 5.0.0 of the Andes Vector Small Int Handling Extension specification](https://github.com/andestech/andes-v5-isa/releases/download/ast-v5_4_0-release/AndeStar_V5_ISA_Spec_UM165-v1.5.08-20250317.pdf) by Andes Technology. All instructions are prefixed with `nds.` as described in the specification.

`XAndesVSINTLoad`

: LLVM implements [version 5.0.0 of the Andes Vector INT4 Load Extension specification](https://github.com/andestech/andes-v5-isa/releases/download/ast-v5_4_0-release/AndeStar_V5_ISA_Spec_UM165-v1.5.08-20250317.pdf) by Andes Technology. All instructions are prefixed with `nds.` as described in the specification.

`XAndesVPackFPH`

: LLVM implements [version 5.0.0 of the Andes Vector Packed FP16 Extension specification](https://github.com/andestech/andes-v5-isa/releases/download/ast-v5_4_0-release/AndeStar_V5_ISA_Spec_UM165-v1.5.08-20250317.pdf) by Andes Technology. All instructions are prefixed with `nds.` as described in the specification.

`XAndesVDot`

: LLVM implements [version 5.0.0 of the Andes Vector Dot Product Extension specification](https://github.com/andestech/andes-v5-isa/releases/download/ast-v5_4_0-release/AndeStar_V5_ISA_Spec_UM165-v1.5.08-20250317.pdf) by Andes Technology. All instructions are prefixed with `nds.` as described in the specification.

`XSMTVDot`

: SpacemiT defines [Integrated Matrix Extension (IME) specification](https://github.com/spacemit-com/riscv-ime-extension-spec/releases/tag/v1.0).
  LLVM implements the hardware-adapted subset for SpacemiT X60, defined in the [feature document](https://developer.spacemit.com/documentation?token=BWbGwbx7liGW21kq9lucSA6Vnpb#2.1) by SpacemiT. All instructions are prefixed with `smt.` as described in the implementation guide. Note that this implemented subset is `version 1.0.0 of the SpacemiT Vector Dot Product Extension specification`, which is strictly a subset of the full IME specification to reflect the capabilities of SpacemiT X60 hardware correctly.

`XSMTVDotII`

: SpacemiT defines the [Integrated Matrix Extension (IME) specification](https://github.com/spacemit-com/docs-ai/blob/main/en/architecture/ime_extension.md)
  LLVM implements the hardware-adapted subset for SpacemiT A100

## Tensix Coprocessor Instructions

The `XTTTensixBH` extension provides an intrinsic which pushes a 32-bit
instruction word to the calling core's own thread of the Tensix coprocessor. It
has two forms:

```llvm
declare void @llvm.riscv.tt.push(i32 %word)
declare void @llvm.riscv.tt.push.const(i32 %word)
```

A word which is a constant after optimization is pushed by a `.ttinsn`
instruction. Any other word, and also a constant which `.ttinsn` cannot encode
because its top two bits are both set, is stored to the address of the core's
instruction buffer, which the backend knows. To push to the thread of another
core, where the hardware allows that, use a volatile store.

`llvm.riscv.tt.push.const` is for words which have to be pushed by `.ttinsn`,
because making them at run time would take too long. It is an error if the word is
not a constant in instruction selection. The word may become one through inlining
and other optimizations, so it doesn't have to be a constant in the IR, and
without optimization usually only those which are already one there are accepted.
A constant whose top two bits are both set is an error too, as no Tensix
instruction has such a word. All else below is the same for both forms.

A push behaves like a volatile store to memory which the program cannot
otherwise access:

- Pushes are not removed or repeated, and they are not reordered with each other,
  with volatile accesses, with fences, or with inline assembly that has side
  effects.
- Ordinary loads and stores may be moved across a push, or removed if they are
  redundant or dead. If the coprocessor accesses the same memory, use volatile
  accesses or a fence.
- The order is that in which the core issues the instructions. As with other
  stores, the hardware does not promise that a push and an access to a different
  memory region take effect in that order. See [the documentation of the memory
  ordering](https://github.com/tenstorrent/tt-isa-documentation/blob/main/TensixTile/BabyRISCV/MemoryOrdering.md).

There are no intrinsics for particular Tensix instructions such as `REPLAY` and
`INCRWC`: these are pushes of a word with that instruction's encoding.

With optimization, sequences of SFPU instructions which are repeated in a
function are [recorded in the replay
buffer](https://github.com/tenstorrent/tt-isa-documentation/blob/main/TensixTile/TensixCoprocessor/REPLAY.md)
of the coprocessor while they are executed for the first time, and then played.
This makes the code smaller. The coprocessor executes the same instructions in
the same order, also if the program pushes them as words. Some rules make this
work together with programs that use the replay buffer themselves:

- Only slots 0 to 15 are used, unless the function attribute
  `"tt-tensix-replay-buffer-size"` has another number, up to `"32"`. `"0"` turns
  this off. In Clang, `-mtt-tensix-replay-buffer-size=` and
  `-mno-tt-tensix-optimize-replay` set the attribute.
- Slots which any function of the module records or plays with `REPLAY` are not
  used. This includes every constant in the module that has the form of a
  `REPLAY`, also as a part of a larger constant such as a structure or an array
  of bytes, because it could be for a `MOP`.
- No slots are used if this cannot be known: if the module calls external
  functions or function pointers, pushes words or has inline assembly for which
  it is not known if they contain a `REPLAY`, writes a word that is not known to
  the configuration of the MOP expander, or passes the address of that or of the
  instruction buffer to a function. `-Rpass-missed=riscv-replay-slots` shows the
  reason.
- The compiler does not notice a `REPLAY` for a `MOP` which is only computed at
  run time and written through an address that is only known at run time, without
  `volatile`.
- Nothing is expected to be in the buffer after a call. Code in other modules
  which calls functions of this one must also not expect that these slots still
  have the same contents afterwards. Use the attribute, or `REPLAY` in this
  module, to reserve slots that it needs.
- An interrupt handler must not push anything if it can interrupt SFPU code.

Clang provides `__builtin_rvtt_ttinsn`, `__builtin_rvtt_ttreplay`,
`__builtin_rvtt_ttincrwc` and `__builtin_rvtt_synth_opcode`, with the signatures
used by Tenstorrent's GCC. They differ from it in these ways:

- The instruction buffer argument is ignored, because it can only be null or the
  core's own instruction buffer.
- A word or `REPLAY` length which is not constant is accepted even if the
  instruction buffer is null.
- Arguments of `ttreplay` and `ttincrwc` that must be constant for GCC may be
  variable. Their range is only checked if they are constant expressions, and
  excess bits are ignored otherwise.
- The flags and register masks of `ttinsn` have no effect.
- `__builtin_rvtt_synth_opcode(ID, N)` returns `N`. The instruction bits that
  GCC would add to it are added by the `__builtin_rvtt_ttreplay` which has the
  same ID.

## Atomics on Tenstorrent Baby Cores

The `tt-bh` and `tt-bh-tensix` CPUs have `Zaamo`, but neither `Zalrsc` nor
`Zacas`, and share memory with other cores and with the NoC. Compare-and-swap
cannot be built from AMOs for more than two cores, except with a lock that
everything which writes the memory would have to take. Therefore there is no
correct library function for the operations that have no instruction, and these
are errors instead of calls of `__sync_*` or `__atomic_*` functions:

- compare-and-swap, `nand`, floating-point and other operations which need a
  compare-and-swap loop
- operations on bytes and halfwords, other than `and`, `or`, `xor`, and exchange
  with zero or all ones, which use an AMO on the containing word
- anything larger than a word, or misaligned

A program which has its own functions that are correct for how it uses the memory,
for instance because only one core accesses it, can call them by name, or turn
the errors back into the usual calls with the `-no-atomic-libcalls` feature.

AMOs only work on L1 memory. On a core's local data memory, which holds the stack
and all global variables with Tenstorrent's linker scripts, they hang the core.
Other cores do not access that memory, so with the `no-amo-on-local-data` feature,
which these CPUs have by default, all atomic operations on a global variable or a
stack object are done with plain loads and stores. This includes compare-and-swap
and the other operations above. They then don't act as a fence for other memory.

- A variable with an explicit section other than `.data`, `.bss`, `.rodata` and
  their variants is assumed to be in L1.
- It is an error if the variable is only declared, if the address could be of a
  local object or something else, or if there are functions with the `interrupt`
  attribute in the module, since a handler could run between the load and the
  store. Handlers in another module are not noticed.
- If the compiler cannot see what an address points to, for example in a function
  that takes a pointer and is not inlined, it uses an AMO, and nothing warns of
  the hang. This is common without optimization.

Use `-no-amo-on-local-data` if a linker script puts ordinary global variables in
memory that is shared with other cores.

## Registers and Variables of Tenstorrent Blackhole

Programs for the `tt-bh` CPUs often access hardware registers in a loop. The
optimizer knows for these CPUs that such an access doesn't read or change global
variables. So it can keep a variable in a CPU register, and move ordinary loads
and stores of variables over the access. Volatile accesses, including those of
volatile variables, keep their number, size and order.

- A register is an address in `0xFFB20000` to `0xFFB8FFFF` or `0xFFE00000` to
  `0xFFEFFFFF` that is made of constants. With an index that is only known at
  run time, the address must not wrap (`getelementptr nuw`).
- A variable is a global variable which is defined, or declared with a known size
  above zero, has no section, and isn't thread-local or weak. A name for
  an address needs a type without a size, such as `extern uint32_t buffer[]`, or a
  section.
- Nothing is assumed about other memory, in particular L1. Use volatile accesses
  or a fence if hardware accesses the same memory as the program.

This is right if the linker puts these variables into the core's local data RAM,
as Tenstorrent's linker scripts do, and if no other core and no NoC transaction
writes to them while the core runs. Otherwise use the function attribute
`"no-tt-local-variables"="true"`, which is `-mno-tt-local-variables` in Clang.
When functions with and without the attribute are inlined into each other, the
result has it. To find out if a problem comes from this,
`-debug-counter=riscv-tt-aa=0-N` only applies the rule N + 1 times.

## Floating Point on Tenstorrent Baby Cores

The cores have most of the `F` and `Zfh` instructions, but these do [not follow
IEEE 754](https://github.com/tenstorrent/tt-isa-documentation/blob/main/TensixTile/BabyRISCV/InstructionSet.md)
in several ways. They are off by default for `tt-bh` and `tt-bh-tensix`, so
floating-point operations are calls of library functions with exact results. The
`+f` and `+zfh` features (`-march=` in Clang) enable them. What the cores lack is
described by features which the CPUs always have:

- `no-fdiv-fsqrt`: `fdiv` and `fsqrt` would hang the core. Division and square
  root are calls of `__divsf3` and `sqrtf`, also with fast-math flags. The
  assembler rejects the instructions.
- `fixed-frm`: All instructions round to nearest even, no matter what their
  rounding mode is, and there are no `frm` and `fflags` CSRs. Conversions to
  integers still round towards zero, with a correction after `fcvt`. `floor`,
  `ceil`, `trunc`, `round` and `lround` are library calls, while `rint`,
  `roundeven` and `lrint` are done inline. It is an error to set another rounding
  mode with `llvm.set.rounding`. Exceptions are never reported, so constrained
  intrinsics with `fpexcept.strict` are accepted, but have no other effect.
- `no-fused-fma`: `fmadd` and similar instructions round the product to 27 bits
  before the addition. `llvm.fma` is a call of `fmaf`. The instructions are used
  for `llvm.fmuladd`, which is what Clang makes from `a * b + c` by default, and
  for operations with the `contract` flag.
- `default-soft-float-abi`: The default ABI is `ilp32` with and without `F`, so
  that objects are compatible with each other and with existing libraries.

There is a difference from IEEE 754 that the compiler does not hide:
`fadd`, `fsub`, `fmul` and the multiply-add instructions treat denormal operands
as zero, and return zero instead of a denormal result. Constant folding and the
library functions do not. Use the `denormal-fp-math` function attribute with
`preserve-sign` if this matters for an optimization. `Zfh` instructions work on
either IEEE half or `bfloat` values, depending on a bit in a CSR, and the
compiler assumes IEEE half.

## Vectors on Tenstorrent Baby Cores

One of the baby cores in Blackhole, RISCV T2, also has [most of the `Zve32f`
instructions](https://github.com/tenstorrent/tt-isa-documentation/blob/main/TensixTile/BabyRISCV/InstructionSet.md#v-standard-extension-for-vector-operations),
with a `VLEN` of 128. Vector instructions hang the other cores, so there are
separate CPUs, `tt-bh-vector` and `tt-bh-vector-tensix`. `-march=` with `zve32f`
works too, but as this only implies a `VLEN` of at least 32, fixed-length vectors
are split into scalars unless `zvl128b` is also there.

- The compiler does not use vectors on its own, neither for loops and scalar
  code nor for `memcpy`. Remove the `no-implicit-vector` feature to change this.
- Vector floating-point operations differ from IEEE 754 as described above.
  Conversions to integers round towards zero, also with intrinsics such as
  `__riscv_vfcvt_rtz_x_f_v_i32m1`, which become a sequence of several
  instructions. Intrinsics with a static rounding mode other than to nearest are
  errors.
- There are no instructions for integer division (`no-vector-int-div`), and for
  floating-point division, square root and estimates (`no-fdiv-fsqrt`). The
  intrinsics for them are errors. Operations on fixed-length vectors are done for
  each element. Scalable vectors can't be split, so these operations, and
  `llvm.fma`, are errors for them, except for integer divisions by a constant.

`<32 x float>` and `<32 x i32>` values of the SFPU intrinsics are always in SFPU
registers. The two kinds of vectors can be used in one function.

## Masks for the Tensix SFPU

The SFPU of Tenstorrent's Tensix cores works on values of 32 lanes, which are
`<32 x i32>` or `<32 x float>` in LLVM IR and stay in its eight registers. The
hardware has a flag for each lane that disables it, and a small stack for these
flags. There are two ways to write code that only applies to some lanes. A
function can use one of them, after inlining.

- `llvm.riscv.tt.sfp.cc.*` are the instructions that depend on the flags or
  change them. An assignment then has to say what stays in disabled lanes. This
  is for C++ code that is written like that.
- `llvm.riscv.tt.sfp.mask.*` have no hidden state. A comparison returns a mask, and
  the compiler sets the flags where a mask needs them. This is meant for other
  languages.

A mask is an ordinary value of type `<32 x i32>`, which is true in all lanes where
it isn't zero. The intrinsics return -1 for true and 0 for false. Any value can be
used as a mask. As with all SFPU values, only intrinsics can do something with a
mask, while phis, `select` with a scalar condition, and functions that are inlined
can pass it on. `and`, `xor`, `icmp` and the like are errors.

| Intrinsic, without `llvm.riscv.tt.sfp.` | Result |
| --- | --- |
| `mask.cmp(a, b, i32 comparison)` | whether the comparison is true |
| `mask.cmp.i(a, i32 b, i32 comparison)` | the same for one number, which does not have to be a constant |
| `mask.and(x, y)`, `mask.or(x, y)`, `mask.xor(x, y)`, `mask.not(x)` | |
| `mask.all()` | true in all lanes |
| `mask.merge(mask, new, old)` | `new` where the mask is true, `old` elsewhere |
| `mask.iadd(a, b, i32 modifier)`, `mask.iadd.i(a, i32 b, i32 modifier)` | the sum or difference, and a mask from its sign |
| `mask.lz(a, i32 modifier)` | the number of leading zeros, and whether `a` is (not) zero |
| `mask.exexp(a, i32 modifier)` | the exponent, and a mask from its sign |
| `mask.store(mask, value, ...)` | the operands of `store` follow the mask |
| `mask.writeconfig(mask, value, ...)`, `mask.writeconfig.i(mask, ...)` | the same for `writeconfig` |
| `mask.readconfig(mask, old, ...)`, `mask.cast.rand(mask, old, ...)`, `mask.stochrnd.*rand(mask, old, ...)` | `old` where the mask is false. Those lanes do not take a new random number |

A comparison is the sum of a relation: `<` (0), `>=` (1), `==` (2), `!=` (3), `>` (4)
or `<=` (5); and of a type: unsigned (0) or signed (16) integers, sign-magnitude
integers (32), or floating-point values (48). Integers are compared by the sign of
their 32-bit difference, which is wrong if that overflows. The names of `mask.cmp`,
`mask.cmp.i`, `mask.merge` and `mask.store`, among others, need a suffix for the
type, such as `.v32i32`. `IntrinsicsRISCVXTTSFPU.td` has all details.

All other operations, such as `llvm.riscv.tt.sfp.iadd`, belong to this form too.
They compute all lanes, as far as anything can tell. This is `if (a < 0) a += b;`:

```llvm
%m = call <32 x i32> @llvm.riscv.tt.sfp.mask.cmp.i.v32i32(<32 x i32> %a, i32 0, i32 16)
%s = call <32 x i32> @llvm.riscv.tt.sfp.iadd(<32 x i32> %a, <32 x i32> %b, i32 4)
%r = call <32 x i32> @llvm.riscv.tt.sfp.mask.merge.v32i32(<32 x i32> %m, <32 x i32> %s, <32 x i32> %a)
```

It becomes `sfpsetcc`, `sfpiadd` and `sfpencc`. Some things are good to know:

- Nested conditions are written with `mask.and`. The compiler finds out which masks
  contain others or are their complement, and it does not matter how they are
  written. It keeps the flags over branches and loops if all paths to a block agree,
  and enables all lanes otherwise.
- A mask needs a register if it is used as a value, comes from a phi or a `select`,
  or is an exclusive or. Otherwise it is computed again where necessary, and needs
  the operands of its comparisons. Running out of registers is an error.
- Instructions from `llvm.riscv.tt.push` and inline assembly run with all lanes
  enabled. If they disable lanes, they have to enable them again before the next
  SFPU intrinsic, call or branch. This is an error otherwise, as far as the
  compiler knows the instructions. What a `mop`, a `replay` or an `sfploadmacro`
  runs is not known, and is expected to follow this rule. All lanes are also
  enabled where a recording with `replay` starts, so that it doesn't get
  instructions that belong to earlier masks. The same is true for functions that
  are not inlined: all lanes are enabled when they are called.
- Loops and variables need optimization, as for all SFPU code.
- An operand made by `splat` from a constant becomes the immediate of the
  instruction where there is such a form, also without masks: for `iadd`, `shft`,
  `setexp`, `setman`, `setsgn`, `mul`, `add` and `stochrnd.descale`.

## `ebreak` on Tenstorrent Baby Cores

`ebreak` pauses a baby core for a debugger. On Wormhole and Blackhole, a hardware
bug makes it [unsafe to resume](https://github.com/tenstorrent/tt-isa-documentation/blob/main/TensixTile/BabyRISCV/DebugInterface.md#resuming-execution)
if there are loads among the next instructions. With the `tt-fix-ebreak` feature,
which `tt-bh` and `tt-bh-tensix` have by default, the compiler puts eight `nop`
after

- `llvm.debugtrap` (`__builtin_debugtrap`)
- inline assembly whose last instruction is `ebreak`

but not after `llvm.trap` (`__builtin_trap`), from which nothing resumes, or after
an `ebreak` with further instructions in the same inline assembly. Use
`-tt-fix-ebreak` to save the code size if nothing ever resumes. This corresponds
to `-mtt-fix-whbhebreak` in Tenstorrent's GCC.

## Calling Intrinsics as External Functions

Compilers for other languages usually bring their own version of LLVM. If that
does not know an intrinsic, it may reject the name. Such a language can declare
an ordinary external function with a reserved name instead, and the RISC-V
backend turns its calls into calls of the intrinsic.

The name is two underscores followed by the full name of the intrinsic, which
must start with `llvm.riscv.`. For languages where a name has to be an
identifier, all dots can be replaced by underscores:

```rust
unsafe extern "C" {
    // llvm.riscv.tt.grevi
    safe fn __llvm_riscv_tt_grevi(x: u32, control: u32) -> u32;
}
```

If the name has any dots, underscores in it are left as they are. An overloaded
intrinsic needs the suffixes for its types, as in
`__llvm_riscv_vadd_v32i32_v32i32_i32`. Types that contain a structure, array or
target type are not supported there.

Each parameter and the result have the type of the intrinsic's, or are passed in
one of the ways in which C ABIs pass vectors and structures:

- A parameter that is a pointer, where the intrinsic has none, points to the
  argument in memory. Without an `align` attribute, only an alignment of one is
  assumed, unless more is known about the pointer.
- If the external function returns nothing and the intrinsic has a result, the
  external function has an additional first parameter, which points to memory for
  the result.
- Another type of the same size, such as `i64` for `<2 x i32>`, is converted.
- Structures and arrays can be different if they consist of the same values in the
  same order, such as `[2 x i32]` for `{i32, i32}`, or `[1 x i32]` for `i32`.

This happens in the `riscv-external-intrinsics` pass at the start of the
optimization pipelines, so inlining and other optimizations work as for any
other call of the intrinsic. Memory which was only used for passing arguments is
removed. The pass runs again after inlining, because an argument which has to be
a constant may only be one then, and once more in code generation, so the
optimizer is not required. In that last run, all remaining problems are reported
as errors: a name which is not that of an intrinsic, a wrong signature, an
argument which is not a constant or not in the range the intrinsic allows, or
using the function other than by calling it. Most of them are found in the first
run already if the optimizer is used. A function which passes its own parameter
as a constant argument has to be gone by then, so with separate compilation or
ThinLTO it must be internal.

A function which has a body is not affected, whatever its name.

## Experimental C Intrinsics

In some cases an extension is non-experimental but the C intrinsics for that
extension are still experimental. To use C intrinsics for such an extension
from `clang`, you must add `-menable-experimental-extensions` to the command
line. This currently applies to the following extensions:

No extensions have experimental intrinsics.

## Long (>32-bit) Instruction Support

RISC-V is a variable-length ISA, but the standard currently only defines 16- and 32-bit instructions. The specification describes longer instruction encodings, but these are not ratified.

The LLVM disassembler, `llvm-objdump`, does use the longer instruction encodings described in the specification to guess the instruction length (up to 176 bits) and will group the disassembly view of encoding bytes correspondingly.

The LLVM integrated assembler for RISC-V supports two different kinds of `.insn` directive, for assembling instructions that LLVM does not yet support:

- `.insn type, args*` which takes a known instruction type, and a list of fields. You are strongly recommended to use this variant of the directive if your instruction fits an existing instruction type.
- `.insn [ length , ] encoding` which takes an (optional) explicit length (in bytes) and a raw encoding for the instruction. When given an explicit length, this variant can encode instructions up to 64 bits long. The encoding part of the directive must be given all bits for the instruction, none are filled in for the user. When used without the optional length, this variant of the directive will use the LSBs of the raw encoding to work out if an instruction is 16 or 32 bits long. LLVM does not infer that an instruction might be longer than 32 bits - in this case, the user must give the length explicitly.

It is strongly recommended to use the `.insn` directive for assembling unsupported instructions instead of `.word` or `.hword`, because it will produce the correct mapping symbols to mark the word as an instruction, not data.

## Global Pointer (GP) Relaxation and the Small Data Limit

Some of the RISC-V psABI variants reserve `gp` (`x3`) for use as a "Global Pointer", to make generating data addresses more efficient.

To use this functionality, you need to be doing all of the following:

- Use the `medlow` (aka `small`) code model;
- Not use the `gp` register for any other uses (some platforms use it for the shadow stack and others as a temporary -- as denoted by the `Tag_RISCV_x3_reg_usage` build attribute);
- Compile your objects with Clang's `-mrelax` option, to enable relaxation annotations on relocatable objects (this is the default, but `-mno-relax` disables these relaxation annotations);
- Compile for a position-dependent static executable (not a shared library, and `-fno-PIC` / `-fno-pic` / `-fno-pie`); and
- Use LLD's `--relax-gp` option.

LLD will relax (rewrite) any code sequences that materialize an address within 2048 bytes of `__global_pointer$` (which will be defined if it is used and does not already exist) to instead generate the address using `gp` and the correct (signed) 12-bit immediate. This usually saves at least one instruction compared to materialising a full 32-bit address value.

There can only be one `gp` value in a process (as `gp` is not changed when calling into a function in a shared library), so the symbol is only defined and this relaxation is only done for executables, and not for shared libraries. The linker expects executable startup code to put the value of `__global_pointer$` (from the executable) into `gp` before any user code is run.

Arguably, the most efficient use for this addressing mode is for smaller global variables, as larger global variables likely need many more loads or stores when they are being accessed anyway, so the cost of materializing the upper bits can be shared.

Therefore the compiler can place smaller global variables into sections with names starting with `.sdata` or `.sbss` (matching sections with names starting with `.data` and `.bss` respectively). LLD knows to define the `global_pointer$` symbol close to these sections, and to lay these sections out adjacent to the `.data` section.

Clang's `-msmall-data-limit=` option controls what the threshold size is (in bytes) for a global variable to be considered small. `-msmall-data-limit=0` disables the use of sections starting `.sdata` and `.sbss`. The `-msmall-data-limit=` option will not move global variables that have an explicit data section, and will keep globals in separate sections if you are using `-fdata-sections`.

The small data limit threshold is also used to separate small constants into sections with names starting with `.srodata`. LLD does not place these with the `.sdata` and `.sbss` sections as `.srodata` sections are read only and the other two are writable. Instead the `.srodata` sections are placed adjacent to `.rodata`.

Data suggests that these options can produce significant improvements across a range of benchmarks.

## Save/Restore Support

In some circumstances, LLVM may not emit `__riscv_restore_<N>` tail calls when it has used `__riscv_save_<N>` to save GPRs. This is done intentionally -- specifically when the `__riscv_restore_<N>` call does not support functionality that can be emitted inline before or after a `__riscv_save<N>` call. We still emit the `__riscv_save_<N>` call so that the code size impact of inlining the restore sequence is not as severe as if we also inlined the save sequence.

## Sanitizers

:::{note}
This is a summary of the current state of sanitizers, and not an official support statement.
:::

- UBSan is not platform-specific, and should work out of the box.

- ASan and TSan already have shadow mappings defined for Linux on RISC-V, and are likely to work.

- HWASan is also likely to work, though RISC-V Pointer Masking (very new) is needed as well to make it run efficiently.

- Memtag: N/A - there is currently no ratified RISC-V memory tagging spec.

- MSan is unlikely to work: there are currently no RISC-V-specific shadow mappings (this is probably easy to fix; perhaps the default Linux 64-bit mapping will work) and MSan does not explicitly handle any of the `@llvm.riscv.*` intrinsics (this is significantly more work to fix).

  Some intrinsics will be handled correctly anyway, if the RISC-V intrinsic is auto-upgraded into cross-platform LLVM intrinsics. Some others will be "heuristically" handled (possibly incorrectly). The rest will default to the "strict" handler, which checks that all the parameters are fully initialized.

  MSan intrinsics support is only required if code (including dependencies) manually calls the intrinsic.

## Scheduling Model and Tuning

RISC-V is highly configurable, meaning its scheduling models could be highly diversified as well. Yet we still believe it is helpful to provide a "generic" tuning processor / scheduling model that represents the "lowest common denominator" RISC-V implementation at the time. The idea is that it could serve as a "good-enough" baseline model for performance tuning purposes on some of the most common use cases.

Though details of this generic scheduling model might evolve over time, we always have some _expectations_ on the kind of processors it is used for.

For example, the `generic` tuning processor is expected to target in-order, superscalar application processors designed for general-purpose computing. It is usually RVA22U64- or RVA23U64-capable intended to run Linux. The `generic-ooo` has a similar set of expectations, except it is targeting out-of-order application processors.

Right now, we simply assign a scheduling model that is widely used by the community to `generic`. But in the future, we can create a standalone scheduling model for `generic`, or even create a generic model for each of the individual sectors. For example, a `generic-embedded` for embedded processors and a `generic-server` for server workloads.

These future generic models could even serve as the "base" model for other scheduling models to derive from: it's not uncommon for multiple processors to share a similar set of instruction scheduling info except a few key instructions, and this is especially true for RISC-V given its highly configurable nature. If we could design the base model in a way that it can be _parameterized_ by subtarget tuning features, we can substitue the traditional way of creating individual scheduling models with a combination of base scheduling model + different subtarget features.

## Processor-Specific Tuning Feature String

Due to RISC-V's highly configurable nature, it is often desirable to share a single scheduling model across multiple similar RISC-V processors that only differ in a small number of (uArch) tuning features. An example of such tuning feature could be whether the latency of vector operations depend on VL or not. This could be extended to tuning features that are not directly connected to scheduling model but other parts of the RISC-V backend, like the cost of `vrgather.vv` instruction.

To that end, RISC-V LLVM supports a tuning feature string format, through frontend flags like `-mtune` in Clang, to help users building a performance model by "configuring" an existing tune CPU, along with its scheduling model. For example, this flag

```text
-mtune=sifive-x280:single-element-vec-fp64
```

takes `sifive-x280` as the "base" tune CPU and configured it with `single-element-vec-fp64`. This gives us a performance model that looks exactly like that of `sifive-x280`, except some of the 64-bit vector floating point instructions now produce only a single element per cycle due to `single-element-vec-fp64`.

More formally speaking, each tuning feature string has the following format:

```text
<tune-cpu>[":"<tune-features>]?
```

where

```text
tune-cpu ::= 'tuning CPU name in lower case'
directive ::= "[a-zA-Z0-9\_-]+"
tune-features ::= directive ["," directive]*
```

A *directive* can and can only _enable_ or _disable_ a certain tuning feature from the tuning CPU. A **positive directive**, like the `single-element-vec-fp64` we just saw, enables an additional tuning feature in the associated tuning model. A **negative directive**, on the other hand, removes a certain tuning feature. For example, `sifive-x390` already has the `single-element-vec-fp64` feature, and we can use

```text
"sifive-x390:full-vec-fp64"
```

to create a new performance model that looks nearly the same as `sifive-x390` except `single-element-vec-fp64` being cut out. In this case, `full-vec-fp64` is a negative directive.

There are some rules for the list of directives, though:

1. The same directive cannot appear more than once.
2. The positive and negative directives that belong to the same feature cannot appear at the same time.
3. If a feature implies other features -- for example, `short-forward-branch-imul` implies `short-forward-branch-ialu` -- then the _implied_ features are subject to the previous two rules, too. For example, we cannot write _"short-forward-branch-imul,no-short-forward-branch-ialu"_, because the feature implied by `short-forward-branch-imul` violates rule 2.

In addition to the rules listed above, right now, this string only accepts directives that are explicitly supported by the tune CPU. For example, _"sifive-x280:prefer-w-inst"_ is not a valid string as `prefer-w-inst` is not supported by `sifive-x280` at this moment. Vendors of these processors are expected to maintain the compatibility of their supported directives across different versions. There have been lots of discussions on having "generic" features that are universally supported by all RISC-V CPUs, yet many concerns -- including the difficulty to maintain compatibility across _all_ CPU targets and versions -- make us decide to table this issue until we find a reliable process to select such features.


## Global Instruction Selection

There is only partial support for using LLVM's GlobalISel framework for RISC-V instruction selection, and users should consider the implementation to be experimental at this time.

Please do not file issues for unsupported, incomplete, or crashing RISC-V GlobalISel code generation cases, especially if these cases have come from a fuzzer or other automated exploration tool.
It is not neccessary to file an issue before making improvements to LLVM, and this especially applies to RISC-V GlobalISel.


