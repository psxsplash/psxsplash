#!/bin/bash
# The boot logo's section goes to the heap after the logo played (src/ui/bootlogo.ld), so nothing else may be in it.
# usage: tests/bootlogo-section.sh <psxsplash.elf> [nm]
nm=${2:-$(command -v mipsel-none-elf-nm mipsel-linux-gnu-nm | head -1)}
$nm -n "$1" | awk '
    $3 == "__boot_logo_start" { from = $1 }
    $3 == "__boot_logo_end" { to = $1 }
    { at[NR] = $1; kind[NR] = $2; name[NR] = $3 }
    END {
        if (from == "" || to == "") { print "fail: no boot logo section"; exit 1 }
        for (i = 1; i <= NR; i++) {
            if (at[i] < from || at[i] >= to || name[i] ~ /^__[a-z]/) continue  # ends of other sections
            if (kind[i] ~ /[WwVv]/ || name[i] !~ /^_Z(ZN|N|NK)(9psxsplash8(BootLogo|bootlogo)|12_GLOBAL__N_1)/) {
                print "fail: " name[i] " is in the boot logo section, and it is not the logo'"'"'s own"; bad = 1
            }
            n++
        }
        if (n < 8) { print "fail: " n " symbols in the boot logo section"; exit 1 }
        if (!bad) print "pass: " n " symbols"
        exit bad
    }'
