#include "svdpi.h"
#include <stdio.h>

// Every way to read and write the elements of an open array

DPI_DLLESPEC int dpi5_bit(const svOpenArrayHandle h)
{
   int count = 0;
   for (int i = svLow(h, 1); i <= svHigh(h, 1); i++) {
      const svBit b = svGetBitArrElem(h, i);
      if (b != svGetBitArrElem1(h, i) || b != *(svBit *)svGetArrElemPtr(h, i))
         return -1;

      count += b;
      if (i & 1)
         svPutBitArrElem(h, !b, i);
      else
         svPutBitArrElem1(h, !b, i);
   }

   return count;
}

DPI_DLLESPEC int dpi5_logic(const svOpenArrayHandle h)
{
   int unknown = 0;
   for (int i = svLow(h, 1); i <= svHigh(h, 1); i++) {
      const svLogic l = svGetLogicArrElem(h, i);
      if (l != svGetLogicArrElem1(h, i))
         return -1;

      switch (l) {
      case sv_0: svPutLogicArrElem(h, sv_z, i); break;
      case sv_1: svPutLogicArrElem1(h, sv_x, i); break;
      case sv_z: svPutLogicArrElem(h, sv_0, i); unknown++; break;
      case sv_x: svPutLogicArrElem(h, sv_1, i); unknown++; break;
      }
   }

   return unknown;
}

DPI_DLLESPEC void dpi5_vec(const svOpenArrayHandle bits,
                           const svOpenArrayHandle logics)
{
   // Copies in both directions
   for (int i = svLow(bits, 1); i <= svHigh(bits, 1); i++) {
      svBitVecVal b[2];
      svLogicVecVal l[2];
      svGetBitArrElemVecVal(b, bits, i);
      svGetLogicArrElemVecVal(l, logics, i);

      svLogicVecVal nl[2] = {
         { .aval = b[0], .bval = 0 },
         { .aval = b[1], .bval = 0xf }
      };
      svBitVecVal nb[2] = { l[0].aval & ~l[0].bval, l[1].aval & ~l[1].bval };

      svPutBitArrElemVecVal(bits, nb, i);
      svPutLogicArrElemVecVal(logics, nl, i);
   }
}

DPI_DLLESPEC void dpi5_select(svBitVecVal *b, svLogicVecVal *l, int nbits)
{
   // Rotate by one bit
   const svBit b0 = svGetBitselBit(b, 0);
   const svLogic l0 = svGetBitselLogic(l, 0);
   for (int i = 0; i + 1 < nbits; i++) {
      svPutBitselBit(b, i, svGetBitselBit(b, i + 1));
      svPutBitselLogic(l, i, svGetBitselLogic(l, i + 1));
   }
   svPutBitselBit(b, nbits - 1, b0);
   svPutBitselLogic(l, nbits - 1, l0);
}

DPI_DLLESPEC void dpi5_wrong(const svOpenArrayHandle h)
{
   // Outside the bounds and the wrong type
   if (svGetArrElemPtr(h, svHigh(h, 1) + 1) != 0)
      printf("FAILED\n");
   if (svGetBitArrElem(h, svLow(h, 1) - 1) != 0)
      printf("FAILED\n");
   if (svGetLogicArrElem(h, svLow(h, 1)) != sv_x)
      printf("FAILED\n");
   if (svLeft(h, 2) != 0 || svIsDisabledState() != 0)
      printf("FAILED\n");
   svAckDisabledState();
   fflush(stdout);
}
