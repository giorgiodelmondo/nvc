#include "svdpi.h"

// Vectors and functions with many arguments

DPI_DLLESPEC void dpi2_bits(const svBitVecVal *a, svBitVecVal *b,
                            svBitVecVal *c, int nbits)
{
   for (int i = 0; i < SV_PACKED_DATA_NELEMS(nbits); i++) {
      b[i] = ~a[i];     // The unused bits are ignored
      c[i] += a[i];
   }
}

DPI_DLLESPEC void dpi2_logic(const svLogicVecVal *a, svLogicVecVal *b,
                             svLogicVecVal *c, int nbits)
{
   for (int i = 0; i < SV_PACKED_DATA_NELEMS(nbits); i++) {
      b[i].aval = ~a[i].aval;
      b[i].bval = a[i].bval;
      c[i] = a[i];
   }
}

DPI_DLLESPEC void dpi2_reverse(const svLogicVecVal *a, svLogicVecVal *b,
                               int nbits)
{
   for (int i = 0; i < nbits; i++)
      svPutBitselLogic(b, nbits - i - 1, svGetBitselLogic(a, i));
}

DPI_DLLESPEC void dpi2_swap(const svBitVecVal *a, svBitVecVal *b, int nbits,
                            int part)
{
   for (int i = 0; i < nbits; i += part) {
      svBitVecVal tmp;
      svGetPartselBit(&tmp, a, i, part);
      svPutPartselBit(b, tmp, nbits - i - part, part);
   }
}

DPI_DLLESPEC void dpi2_swap4(const svLogicVecVal *a, svLogicVecVal *b,
                             int nbits, int part)
{
   for (int i = 0; i < nbits; i += part) {
      svLogicVecVal tmp;
      svGetPartselLogic(&tmp, a, i, part);
      svPutPartselLogic(b, tmp, nbits - i - part, part);
   }
}

DPI_DLLESPEC int dpi2_color(int c, int *next)
{
   *next = (c + 1) % 3;
   return c;
}

DPI_DLLESPEC int dpi2_seventy(int a0, int *b0, int a1, int *b1, int a2, int
      *b2, int a3, int *b3, int a4, int *b4, int a5, int *b5, int a6, int *b6,
      int a7, int *b7, int a8, int *b8, int a9, int *b9, int a10, int *b10,
      int a11, int *b11, int a12, int *b12, int a13, int *b13, int a14, int
      *b14, int a15, int *b15, int a16, int *b16, int a17, int *b17, int a18,
      int *b18, int a19, int *b19, int a20, int *b20, int a21, int *b21, int
      a22, int *b22, int a23, int *b23, int a24, int *b24, int a25, int *b25,
      int a26, int *b26, int a27, int *b27, int a28, int *b28, int a29, int
      *b29, int a30, int *b30, int a31, int *b31, int a32, int *b32, int a33,
      int *b33, int a34, int *b34)
{
   int sum = 0;
   sum += a0 * 0, *b0 = a0 * 2;
   sum += a1 * 1, *b1 = a1 * 2;
   sum += a2 * 2, *b2 = a2 * 2;
   sum += a3 * 3, *b3 = a3 * 2;
   sum += a4 * 4, *b4 = a4 * 2;
   sum += a5 * 5, *b5 = a5 * 2;
   sum += a6 * 6, *b6 = a6 * 2;
   sum += a7 * 7, *b7 = a7 * 2;
   sum += a8 * 8, *b8 = a8 * 2;
   sum += a9 * 9, *b9 = a9 * 2;
   sum += a10 * 10, *b10 = a10 * 2;
   sum += a11 * 11, *b11 = a11 * 2;
   sum += a12 * 12, *b12 = a12 * 2;
   sum += a13 * 13, *b13 = a13 * 2;
   sum += a14 * 14, *b14 = a14 * 2;
   sum += a15 * 15, *b15 = a15 * 2;
   sum += a16 * 16, *b16 = a16 * 2;
   sum += a17 * 17, *b17 = a17 * 2;
   sum += a18 * 18, *b18 = a18 * 2;
   sum += a19 * 19, *b19 = a19 * 2;
   sum += a20 * 20, *b20 = a20 * 2;
   sum += a21 * 21, *b21 = a21 * 2;
   sum += a22 * 22, *b22 = a22 * 2;
   sum += a23 * 23, *b23 = a23 * 2;
   sum += a24 * 24, *b24 = a24 * 2;
   sum += a25 * 25, *b25 = a25 * 2;
   sum += a26 * 26, *b26 = a26 * 2;
   sum += a27 * 27, *b27 = a27 * 2;
   sum += a28 * 28, *b28 = a28 * 2;
   sum += a29 * 29, *b29 = a29 * 2;
   sum += a30 * 30, *b30 = a30 * 2;
   sum += a31 * 31, *b31 = a31 * 2;
   sum += a32 * 32, *b32 = a32 * 2;
   sum += a33 * 33, *b33 = a33 * 2;
   sum += a34 * 34, *b34 = a34 * 2;
   return sum;
}
