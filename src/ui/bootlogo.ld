/*
    The boot logo's code and data in one piece, which main.cpp gives to the heap
    once the logo has played. Only what bootlogo.cpp defines itself may be in here:
    an inline function it shares with another file would be gone for both. Its
    namespaces are the filter for that, and tests/bootlogo-section.sh checks it.
*/
SECTIONS {
    .bootlogo : ALIGN(8) {
        __boot_logo_start = .;
        *bootlogo.*o(.text._ZN9psxsplash8BootLogo* .text._ZNK9psxsplash8BootLogo* .text._ZZN9psxsplash8BootLogo*
                     .text._ZN12_GLOBAL__N_1* .rodata._ZN9psxsplash8bootlogo*)
        . = ALIGN(8);
        __boot_logo_end = .;
    }
}
INSERT AFTER .rodata;
__boot_logo_size = __boot_logo_end - __boot_logo_start;
