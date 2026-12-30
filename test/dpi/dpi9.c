#include "svdpi.h"
#include "vpi_user.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

// A system task which is registered by user code: correct and wrong uses
// of the functions to read and write its arguments

static int failures = 0, checks = 0;

static void check(int ok, const char *what, int line)
{
   checks++;
   if (!ok) {
      vpi_printf((char *)"dpi9.c:%d: failed: %s\n", line, what);
      failures++;
   }
}

#define CHECK(x) check(!!(x), #x, __LINE__)

static void expect_error(const char *text, int line)
{
   s_vpi_error_info info;
   if (!vpi_chk_error(&info)) {
      vpi_printf((char *)"dpi9.c:%d: no error, expected %s\n", line, text);
      failures++;
   }
   else if (strstr(info.message, text) == NULL) {
      vpi_printf((char *)"dpi9.c:%d: error is %s, expected %s\n", line,
                 info.message, text);
      failures++;
   }
   checks++;
}

#define FAILS(call, text) do { call; expect_error(text, __LINE__); } while (0)

static const char *get_str(vpiHandle h, int format)
{
   s_vpi_value v = { .format = format };
   vpi_get_value(h, &v);
   if (vpi_chk_error(NULL))
      return "error";
   return v.value.str;
}

static void put(vpiHandle h, int format, const char *str)
{
   s_vpi_value v = { .format = format };
   v.value.str = (char *)str;
   vpi_put_value(h, &v, NULL, vpiNoDelay);
}

static PLI_INT32 check_calltf(PLI_BYTE8 *userdata)
{
   CHECK(strcmp(userdata, "user data") == 0);

   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   CHECK(call != NULL);
   CHECK(vpi_get(vpiType, call) == vpiSysTaskCall);
   CHECK(vpi_handle(vpiScope, call) == NULL);

   // Wrong handles
   vpiHandle bad = (vpiHandle)(uintptr_t)0xffffff;
   s_vpi_value value = { .format = vpiIntVal };
   FAILS(vpi_get(vpiSize, bad), "invalid handle");
   FAILS(vpi_get_value(bad, &value), "invalid handle");
   FAILS(vpi_put_value(bad, &value, NULL, vpiNoDelay), "invalid handle");
   FAILS(vpi_iterate(vpiArgument, bad), "invalid handle");
   FAILS(vpi_scan(bad), "invalid handle");
   FAILS(vpi_release_handle(bad), "invalid handle");
   FAILS(vpi_handle_by_index(bad, 0), "invalid handle");
   FAILS(vpi_handle_by_name((char *)"x", NULL), "cannot be found by name");
   FAILS(vpi_iterate(vpiNet, call), "not supported for handle");
   FAILS(vpi_iterate(vpiNet, NULL), "not supported for handle");
   FAILS(vpi_scan(call), "is not");
   FAILS(vpi_get(vpiSize, call), "does not have property");
   FAILS(vpi_get_value(call, &value), "cannot evaluate");
   CHECK(vpi_get(vpiTimePrecision, NULL) == -12);
   CHECK(vpi_get(vpiSize, NULL) == vpiUndefined);

   vpiHandle args = vpi_iterate(vpiArgument, call), arg[16];
   int nargs = 0;
   for (vpiHandle h; (h = vpi_scan(args)) != NULL; )
      arg[nargs++] = h;
   CHECK(nargs == 9);
   FAILS(vpi_scan(args), "invalid handle");

   vpiHandle vec = arg[0], num = arg[1], str = arg[2], real = arg[3],
      wire = arg[4], mem = arg[5], op = arg[6], rconst = arg[7],
      wide = arg[8];

   // Properties
   CHECK(vpi_get(vpiType, vec) == vpiReg);
   CHECK(vpi_get(vpiSize, vec) == 12);
   CHECK(vpi_get(vpiSigned, vec) == 0);
   FAILS(vpi_get(vpiConstType, vec), "does not have property");
   CHECK(vpi_get(vpiType, num) == vpiConstant);
   CHECK(vpi_get(vpiConstType, num) == vpiBinaryConst);
   CHECK(vpi_get(vpiSize, num) == 32);
   CHECK(vpi_get(vpiSigned, num) == 1);
   FAILS(vpi_get(vpiOpType, num), "does not have property");
   CHECK(vpi_get(vpiConstType, str) == vpiStringConst);
   CHECK(vpi_get(vpiSize, str) == 24);
   CHECK(vpi_get(vpiConstType, rconst) == vpiRealConst);
   CHECK(vpi_get(vpiType, wire) == vpiNet);
   CHECK(vpi_get(vpiSize, wire) == 4);
   FAILS(vpi_get(vpiOpType, wire), "does not have property");
   CHECK(vpi_get(vpiType, op) == vpiOperation);
   CHECK(vpi_get(vpiOpType, op) == vpiAddOp);
   FAILS(vpi_get(vpiConstType, op), "does not have property");

   // Every format of a vector, vec is 12'hb5x
   CHECK(strcmp(get_str(vec, vpiBinStrVal), "10110101xxxx") == 0);
   CHECK(strcmp(get_str(vec, vpiHexStrVal), "b5x") == 0);
   CHECK(strcmp(get_str(vec, vpiOctStrVal), "55Xx") == 0);
   CHECK(strcmp(get_str(vec, vpiDecStrVal), "X") == 0);
   value.format = vpiIntVal;
   vpi_get_value(vec, &value);
   CHECK(value.value.integer == 0);
   value.format = vpiVectorVal;
   vpi_get_value(vec, &value);
   CHECK(value.value.vector[0].aval == 0xb5f);
   CHECK(value.value.vector[0].bval == 0x00f);
   value.format = vpiSuppressVal;
   FAILS(vpi_get_value(vec, &value), "unsupported number format");

   // A real number
   CHECK(strcmp(get_str(rconst, vpiOctStrVal), "12") == 0);
   CHECK(strcmp(get_str(rconst, vpiBinStrVal), "1010") == 0);
   CHECK(strcmp(get_str(rconst, vpiDecStrVal), "10") == 0);
   CHECK(strcmp(get_str(rconst, vpiHexStrVal), "a") == 0);
   value.format = vpiIntVal;
   vpi_get_value(rconst, &value);
   CHECK(value.value.integer == 10);
   value.format = vpiSuppressVal;
   FAILS(vpi_get_value(rconst, &value), "unsupported real format");

   CHECK(strcmp(get_str(str, vpiStringVal), "abc") == 0);
   CHECK(strcmp(get_str(str, vpiHexStrVal), "616263") == 0);

   // Constants, nets and operations are not changed
   FAILS(put(num, vpiDecStrVal, "5"), "cannot change value of");

   // Elements of a memory
   FAILS(vpi_handle_by_index(vec, 0), "unknown range");
   if (vpi_get(vpiType, mem) == vpiRegArray) {
      vpiHandle elem = vpi_handle_by_index(mem, 2);
      CHECK(elem != NULL);
      CHECK(vpi_get(vpiSize, elem) == 8);
      CHECK(strcmp(get_str(elem, vpiHexStrVal), "22") == 0);
      put(elem, vpiHexStrVal, "Ab");
      CHECK(!vpi_chk_error(NULL));
      FAILS(vpi_handle_by_index(mem, 4), "out of range");
      FAILS(vpi_handle_by_index(mem, -1), "out of range");
      vpi_release_handle(elem);
   }
   else
      CHECK(!"memory argument");

   // Wrong values
   FAILS(put(vec, vpiBinStrVal, "012"), "invalid character 2 in binary");
   FAILS(put(vec, vpiOctStrVal, "8"), "invalid character 8 in octal");
   FAILS(put(vec, vpiHexStrVal, "g"), "invalid character g in hex");
   FAILS(put(vec, vpiDecStrVal, "1a"), "invalid character a in decimal");
   FAILS(put(vec, vpiSuppressVal, ""), "unsupported format");
   put(vec, vpiHexStrVal, "C_zF");
   CHECK(!vpi_chk_error(NULL));

   value.format = vpiIntVal;
   value.value.integer = 7;
   vpi_put_value(real, &value, NULL, vpiNoDelay);
   CHECK(!vpi_chk_error(NULL));

   put(wide, vpiDecStrVal, "-1_000");
   CHECK(!vpi_chk_error(NULL));

   for (int i = 0; i < nargs; i++)
      vpi_release_handle(arg[i]);

   FAILS(vpi_get(vpiSize, vec), "invalid handle");
   CHECK(vpi_flush() == 0);

   vpi_printf((char *)"%d checks, %d failures\n", checks, failures);
   return 0;
}

static PLI_INT32 ops_calltf(PLI_BYTE8 *userdata)
{
   // Print the kind of each operator
   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   vpiHandle args = vpi_iterate(vpiArgument, call);
   for (vpiHandle h; (h = vpi_scan(args)) != NULL; vpi_release_handle(h))
      vpi_printf((char *)" %d", vpi_get(vpiOpType, h));
   vpi_printf((char *)"\n");
   return 0;
}

static PLI_INT32 func_calltf(PLI_BYTE8 *userdata)
{
   // Functions of each type return the value of the counter
   static int counter = 0;
   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   s_vpi_vecval vec = { counter, 0 };
   s_vpi_value value;

   switch (userdata[0]) {
   case 'i':
      if (counter == 0) {
         value.format = vpiStringVal;
         value.value.str = (char *)"x";
         FAILS(vpi_put_value(call, &value, NULL, vpiNoDelay),
               "unsupported format");
      }
      value.format = vpiIntVal;
      value.value.integer = counter;
      break;
   case 'v':
      value.format = vpiVectorVal;
      value.value.vector = &vec;
      break;
   }

   counter++;
   vpi_put_value(call, &value, NULL, vpiNoDelay);
   return vpi_chk_error(NULL);
}

static void add(int type, int functype, const char *name,
                PLI_INT32 (*calltf)(PLI_BYTE8 *), const char *userdata)
{
   s_vpi_systf_data data = {
      .type        = type,
      .sysfunctype = functype,
      .tfname      = (char *)name,
      .calltf      = calltf,
      .user_data   = (char *)userdata,
   };
   vpi_register_systf(&data);
   CHECK(!vpi_chk_error(NULL));
}

DPI_DLLESPEC void dpi9_register(void)
{
   add(vpiSysTask, 0, "$dpi9_check", check_calltf, "user data");
   add(vpiSysTask, 0, "$dpi9_ops", ops_calltf, "");
   add(vpiSysFunc, vpiIntFunc, "$dpi9_int", func_calltf, "int");
   add(vpiSysFunc, vpiIntFunc, "$dpi9_vec", func_calltf, "vec");
}
