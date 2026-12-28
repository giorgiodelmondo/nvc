#include "svdpi.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Types which are passed by value

DPI_DLLESPEC int dpi1_add(int a, int b)
{
   return a + b;
}

DPI_DLLESPEC signed char dpi1_byte(signed char a, signed char *b,
                                   signed char *c)
{
   *b = a - 1;
   *c += a;
   return a * 2;
}

DPI_DLLESPEC unsigned char dpi1_ubyte(unsigned char a)
{
   return a + 1;
}

DPI_DLLESPEC short dpi1_shortint(short a, short *b, short *c)
{
   *b = a - 1;
   *c += a;
   return a * 2;
}

DPI_DLLESPEC unsigned short dpi1_ushortint(unsigned short a)
{
   return a + 1;
}

DPI_DLLESPEC int dpi1_int(int a, int *b, int *c)
{
   *b = a - 1;
   *c += a;
   return a * 2;
}

DPI_DLLESPEC unsigned dpi1_uint(unsigned a)
{
   return a + 1;
}

DPI_DLLESPEC int64_t dpi1_longint(int64_t a, int64_t *b, int64_t *c)
{
   *b = a - 1;
   *c += a;
   return a * 2;
}

DPI_DLLESPEC double dpi1_real(double a, double *b, double *c)
{
   *b = a - 1;
   *c += a;
   return a * 2;
}

DPI_DLLESPEC float dpi1_shortreal(float a, float *b, float *c)
{
   *b = a - 1;
   *c += a;
   return a * 2;
}

DPI_DLLESPEC const char *dpi1_string(const char *a, const char **b,
                                     const char **c)
{
   // The strings must be copied as the buffers are used again
   static char buf[3][100];
   snprintf(buf[0], sizeof(buf[0]), "<%s>", a);
   snprintf(buf[1], sizeof(buf[1]), "b:%s", a);

   char tmp[50];
   snprintf(tmp, sizeof(tmp), "%s", *c);
   snprintf(buf[2], sizeof(buf[2]), "%s+%s", tmp, a);

   *b = buf[1];
   *c = buf[2];
   return buf[0];
}

DPI_DLLESPEC const char *dpi1_null(void)
{
   return NULL;
}

DPI_DLLESPEC void *dpi1_chandle(void *a, void **b, void **c)
{
   static int object;
   *b = a;
   if (*c == NULL)
      *c = &object;
   return *c;
}

DPI_DLLESPEC svBit dpi1_bit(svBit a, svBit *b, svBit *c)
{
   *b = !a;
   *c ^= a;
   return a;
}

DPI_DLLESPEC svLogic dpi1_logic(svLogic a, svLogic *b, svLogic *c)
{
   *b = a;
   *c = sv_z;
   return a;
}

DPI_DLLESPEC double dpi1_many(int a, double b, char c, float d, int64_t e,
                              short f, double g, int h, const char *i,
                              svLogic j, double k, int l)
{
   char buf[200];
   snprintf(buf, sizeof(buf), "%d %g %d %g %d %d %g %d %s %d %g %d", a, b, c,
            d, (int)e, f, g, h, i, j, k, l);
   if (strcmp(buf, "-1 2.5 -3 4.5 -5 -6 7.5 8 nine 3 11.5 -12") != 0) {
      fprintf(stderr, "wrong arguments %s\n", buf);
      abort();
   }

   return a + b + c + d + e + f + g + h + j + k + l;
}

DPI_DLLESPEC int dpi1_task(int a, int *b)
{
   *b = a * 3;
   return 0;
}
