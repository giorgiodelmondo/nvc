#include "svdpi.h"

#include <stdio.h>
#include <string.h>

// Arrays

DPI_DLLESPEC void dpi3_info(const svOpenArrayHandle h, const char **s)
{
   static char buf[100];
   snprintf(buf, sizeof(buf), "[%d:%d] %d..%d %d size %d of [%d:%d] dims %d",
            svLeft(h, 1), svRight(h, 1), svLow(h, 1), svHigh(h, 1),
            svIncrement(h, 1), svSize(h, 1), svLeft(h, 0), svRight(h, 0),
            svDimensions(h));
   *s = buf;
}

DPI_DLLESPEC int dpi3_sum(const svOpenArrayHandle h)
{
   int sum = 0;
   for (int i = svLow(h, 1); i <= svHigh(h, 1); i++)
      sum += *(int *)svGetArrElemPtr1(h, i) * (i + 1);
   return sum;
}

DPI_DLLESPEC void dpi3_index(const svOpenArrayHandle h)
{
   int *p = svGetArrayPtr(h);
   for (int i = 0; i < svSize(h, 1); i++)
      p[i] += i * 100;
}

DPI_DLLESPEC int dpi3_byte(const svOpenArrayHandle h)
{
   const signed char *p = svGetArrayPtr(h);
   int sum = 0;
   for (int i = 0; i < svSizeOfArray(h); i++)
      sum += p[i];
   return sum;
}

DPI_DLLESPEC void dpi3_shortint(const svOpenArrayHandle h)
{
   short *p = svGetArrayPtr(h);
   for (int i = 0; i < svSize(h, 1); i++)
      p[i] = -p[i];
}

DPI_DLLESPEC void dpi3_string(const svOpenArrayHandle h)
{
   static char buf[4][50];
   const char **p = svGetArrayPtr(h);
   for (int i = 0; i < svSize(h, 1) && i < 4; i++) {
      snprintf(buf[i], sizeof(buf[i]), "%s%d", p[i], i);
      p[i] = buf[i];
   }
}

DPI_DLLESPEC void dpi3_real(const svOpenArrayHandle h)
{
   double *p = svGetArrayPtr(h);
   for (int i = 0; i < svSize(h, 1); i++)
      p[i] *= 2;
}

DPI_DLLESPEC void dpi3_shortreal(const svOpenArrayHandle h)
{
   float *p = svGetArrayPtr(h);
   for (int i = 0; i < svSize(h, 1); i++)
      p[i] *= 2;
}

DPI_DLLESPEC void dpi3_chandle(const svOpenArrayHandle h)
{
   static int objects[2];
   void **p = svGetArrayPtr(h);
   for (int i = 0; i < svSize(h, 1) && i < 2; i++)
      p[i] = &objects[i];
}

DPI_DLLESPEC void dpi3_vec(const svOpenArrayHandle h)
{
   for (int i = svLow(h, 1); i <= svHigh(h, 1); i++) {
      svLogicVecVal v[4];
      svGetLogicArrElem1VecVal(v, h, i);
      v[0].aval ^= 0xff;
      v[3].bval |= 1;
      svPutLogicArrElemVecVal(h, v, i);
   }
}

DPI_DLLESPEC void dpi3_bitvec(const svOpenArrayHandle h)
{
   for (int i = svLow(h, 1); i <= svHigh(h, 1); i++) {
      svBitVecVal v;
      svGetBitArrElemVecVal(&v, h, i);
      v += i;
      svPutBitArrElem1VecVal(h, &v, i);
   }
}

DPI_DLLESPEC void dpi3_bit(const svOpenArrayHandle h)
{
   for (int i = svLow(h, 1); i <= svHigh(h, 1); i++)
      svPutBitArrElem(h, !svGetBitArrElem1(h, i), i);
}

DPI_DLLESPEC void dpi3_logic(const svOpenArrayHandle h)
{
   for (int i = svLow(h, 1); i <= svHigh(h, 1); i++)
      svPutLogicArrElem1(h, 3 - svGetLogicArrElem(h, i), i);
}

DPI_DLLESPEC void dpi3_fixed_int(const int *a, int *b)
{
   for (int i = 0; i < 4; i++)
      b[i] = a[i] * 10 + i;
}

DPI_DLLESPEC void dpi3_fixed_real(const double *a, float *b)
{
   for (int i = 0; i < 3; i++)
      b[i] = a[i] / 2 + i;
}

DPI_DLLESPEC void dpi3_fixed_vec(const svLogicVecVal *a, svLogicVecVal *b)
{
   for (int i = 0; i < 3; i++) {
      b[2 * i] = a[2 * i + 1];
      b[2 * i + 1] = a[2 * i];
   }
}

DPI_DLLESPEC void dpi3_fixed_bit(const svLogic *a, svBit *b)
{
   for (int i = 0; i < 4; i++)
      b[i] = a[i] == (i == 3 ? sv_z : i == 2 ? sv_x : i);
}
