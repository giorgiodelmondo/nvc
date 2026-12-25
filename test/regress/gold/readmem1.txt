 01 02 03 xx xx xz 1x xx
** Warning: 0ms+0: readmem1_in.txt: too few words in file for $readmemh into addresses 0 to 7: expected 8 but found 3
 01 02 03 xx xx xz 1x xx
 01 02 03 xx xx 01 02 03
 01 02 03 02 01 01 02 03
** Warning: 0ms+0: readmem1_in.txt:1: too many words in file for $readmemh into addresses 0 to 7
 01 02 03 04 05 06 07 08
** Error: 0ms+0: readmem1_in.txt:1: address @8 is outside the range 0 to 7
 01 02 03 04 05 06 07 08
** Error: 0ms+0: readmem1_in.txt:1: invalid hexadecimal number g
 01 02 03 04 05 06 07 08
01 02 03 xx
f00112233445566778899aabb 0000000000000000000000001 0000000000000000000000002 000000000000000000000000x
00000101 1x0z1111
01 03
f00112233445566778899aabb 000000000000000000000000x
08 01
** Error: 0ms+0: $readmemh address 9 is outside the range of the memory [0:7]
 20 21 22 23 24 25
23 25 20 22
