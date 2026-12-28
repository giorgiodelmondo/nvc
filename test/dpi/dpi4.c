#include "svdpi.h"
#include "vpi_user.h"

#include <stdio.h>
#include <string.h>

// Scopes and callbacks into the simulator

DPI_DLLESPEC const char *dpi4_scope(void)
{
   return svGetNameFromScope(svGetScope());
}

DPI_DLLESPEC int dpi4_line(void)
{
   const char *file;
   int line;
   if (!svGetCallerInfo(&file, &line) || strstr(file, "dpi4") == NULL)
      return -1;
   return line;
}

DPI_DLLESPEC void dpi4_put(int value)
{
   static int values[10], next;
   int *p = &(values[next++ % 10]);
   *p = value;
   svPutUserData(svGetScope(), &dpi4_put, p);
}

DPI_DLLESPEC int dpi4_get(void)
{
   const int *p = svGetUserData(svGetScope(), &dpi4_put);
   return p == NULL ? -1 : *p;
}

DPI_DLLESPEC int dpi4_get_from(const char *name)
{
   svScope scope = svGetScopeFromName(name);
   if (scope == NULL)
      return -2;

   svScope last = svSetScope(scope);
   const int value = dpi4_get();
   svSetScope(last);
   return svGetScope() == last ? value : -3;
}

DPI_DLLESPEC int dpi4_print(const char *str)
{
   return vpi_printf((char *)"%s, version %s\n", str, svDpiVersion());
}

DPI_DLLESPEC int dpi4_next(void)
{
   static int counter;
   return ++counter;
}
