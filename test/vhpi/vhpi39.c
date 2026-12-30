#include "vhpi_test.h"

#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

// Wrong uses of the interface must be reported through vhpi_check_error

static vhpiHandleT root = NULL;

static void __expect_error(const char *what, const char *file, int lineno)
{
   vhpiErrorInfoT info;
   if (!vhpi_check_error(&info))
      vhpi_assert(vhpiFailure, "%s:%d: no error but expected '%s'", file,
                  lineno, what);
   else if (strstr(info.message, what) == NULL)
      vhpi_assert(vhpiFailure, "%s:%d: error '%s' but expected '%s'", file,
                  lineno, info.message, what);
}

#define FAILS(call, what) do {                          \
      call;                                             \
      __expect_error((what), __FILE__, __LINE__);       \
   } while (0)

static vhpiHandleT get(const char *name)
{
   vhpiHandleT h = vhpi_handle_by_name(name, root);
   check_handle(h);
   return h;
}

static vhpiHandleT type_of(const char *name)
{
   vhpiHandleT h = VHPI_CHECK(vhpi_handle(vhpiType, get(name)));
   check_handle(h);
   return h;
}

static void dummy_cb(const vhpiCbDataT *cb_data)
{
}

static void test_handles(void)
{
   vhpiHandleT bad = (vhpiHandleT)(uintptr_t)0xfffff;

   FAILS(vhpi_release_handle(NULL), "invalid handle");
   FAILS(vhpi_release_handle(bad), "invalid handle");
   FAILS(vhpi_get(vhpiKindP, bad), "invalid handle");
   FAILS(vhpi_get_str(vhpiNameP, bad), "invalid handle");
   FAILS(vhpi_get_real(vhpiFloatLeftBoundP, bad), "invalid handle");
   FAILS(vhpi_get_phys(vhpiPhysValP, bad), "invalid handle");
   FAILS(vhpi_handle(vhpiType, bad), "invalid handle");
   FAILS(vhpi_handle_by_name("x", bad), "invalid handle");
   FAILS(vhpi_handle_by_index(vhpiDecls, bad, 0), "invalid handle");
   FAILS(vhpi_iterator(vhpiDecls, bad), "invalid handle");
   FAILS(vhpi_scan(bad), "invalid handle");
   FAILS(vhpi_get_value(bad, NULL), "invalid handle");
   FAILS(vhpi_put_value(bad, NULL, vhpiForce), "invalid handle");
   FAILS(vhpi_remove_cb(bad), "invalid handle");
   FAILS(vhpi_disable_cb(bad), "invalid handle");
   FAILS(vhpi_enable_cb(bad), "invalid handle");
   FAILS(vhpi_get_cb_info(bad, NULL), "invalid handle");
   FAILS(vhpi_get_foreignf_info(bad, NULL), "invalid handle");

   vhpiHandleT s = get("s"), s2 = get("s");
   fail_unless(vhpi_compare_handles(s, s));
   fail_unless(vhpi_compare_handles(s, s2));
   fail_if(vhpi_compare_handles(s, root));
   fail_if(vhpi_compare_handles(s, bad));

   // Use after release
   fail_if(vhpi_release_handle(s2));
   check_error();
   FAILS(vhpi_get(vhpiKindP, s2), "invalid handle");

   FAILS(vhpi_remove_cb(s), "class kind");
   FAILS(vhpi_disable_cb(s), "class kind");
   FAILS(vhpi_enable_cb(s), "class kind");
   FAILS(vhpi_get_cb_info(s, NULL), "class kind");
   FAILS(vhpi_get_foreignf_info(s, NULL), "class kind");
   FAILS(vhpi_scan(s), "class kind");
}

static void test_relations(void)
{
   vhpiHandleT s = get("s");

   FAILS(vhpi_handle(vhpiBaseType, root), "invalid relationship");
   FAILS(vhpi_handle(vhpiPrefix, s), "invalid relationship");
   FAILS(vhpi_handle(vhpiSuffix, s), "invalid relationship");
   FAILS(vhpi_handle(vhpiType, root), "invalid relationship");
   FAILS(vhpi_handle(vhpiParamDecl, s), "class kind");
   FAILS(vhpi_handle(vhpiDesignUnit, s), "not an instance of");
   FAILS(vhpi_handle(vhpiPrimaryUnit, s), "class kind");
   FAILS(vhpi_handle(DEPRECATED_vhpiName, s), "deprecated");
   FAILS(vhpi_handle(vhpiCurRegion, s), "not supported");

   FAILS(vhpi_handle_by_name("nothere", root), "suffix nothere not found");
   FAILS(vhpi_handle_by_name("nothere", NULL), "no design unit instance");
   FAILS(vhpi_handle_by_name("r.nothere", root), "suffix nothere not found");
   FAILS(vhpi_handle_by_name("s.x", root), "suffix x not found");

   FAILS(vhpi_handle_by_index(vhpiArgvs, root, 0), "not supported for parent");
   FAILS(vhpi_handle_by_index(vhpiDecls, NULL, 0), "not supported for parent");
   FAILS(vhpi_handle_by_index(vhpiDecls, root, 10000), "invalid");
   FAILS(vhpi_iterator(vhpiArgvs, root), "relation");
   FAILS(vhpi_iterator(vhpiDecls, s), "relation");
   FAILS(vhpi_iterator(vhpiDecls, type_of("e")), "relation");
   FAILS(vhpi_iterator(vhpiDecls, type_of("r")), "relation");
   FAILS(vhpi_iterator(vhpiDecls, type_of("t")), "relation");
   FAILS(vhpi_iterator(vhpiDecls, type_of("i")), "relation");

   // Shared variable and statements
   int nvars = 0;
   vhpiHandleT it = VHPI_CHECK(vhpi_iterator(vhpiVarDecls, root));
   for (vhpiHandleT h; it && (h = vhpi_scan(it)); )
      nvars++;
   vhpi_printf("found %d variables", nvars);

   int nstmts = 0;
   it = VHPI_CHECK(vhpi_iterator(vhpiStmts, root));
   check_handle(it);
   for (vhpiHandleT h; (h = vhpi_scan(it)); nstmts++)
      check_handle(h);
   fail_unless(nstmts >= 4);
}

static void test_properties(void)
{
   vhpiHandleT s = get("s");
   static const vhpiIntPropertyT not_signal[] = {
      vhpiStateP, vhpiIsCompositeP, vhpiIsScalarP, vhpiArgcP, vhpiRandomSeedP,
      vhpiNumDimensionsP, vhpiIsUnconstrainedP, vhpiLeftBoundP,
      vhpiRightBoundP, vhpiIsUpP, vhpiIsNullP, vhpiIsDiscreteP,
      vhpiBaseIndexP, vhpiNumLiteralsP, vhpiPositionP, vhpiNumFieldsP,
      vhpiModeP, vhpiIsLocalP, vhpiIsGuardedP, vhpiIsSeqStmtP,
      vhpiGenerateIndexP, vhpiCapabilitiesP
   };

   for (int i = 0; i < sizeof(not_signal) / sizeof(not_signal[0]); i++)
      FAILS(fail_unless(vhpi_get(not_signal[i], s) == vhpiUndefined),
            "does not have property");

   FAILS(vhpi_get(vhpiStaticnessP, root), "does not have property");
   FAILS(vhpi_get(vhpiSizeP, root), "does not have property");
   FAILS(vhpi_get(vhpiAccessP, s), "unsupported property");
   FAILS(vhpi_get(vhpiSizeP, NULL), "cannot be used with NULL handle");
   VHPI_CHECK(vhpi_get(vhpiPhaseP, NULL));

   static const vhpiStrPropertyT not_string[] = {
      vhpiToolVersionP, vhpiUnitNameP, vhpiCompNameP, vhpiStrValP,
      vhpiLabelNameP
   };

   for (int i = 0; i < sizeof(not_string) / sizeof(not_string[0]); i++)
      FAILS(fail_unless(vhpi_get_str(not_string[i], s) == NULL),
            "does not have string property");

   FAILS(vhpi_get_str(vhpiLoopLabelNameP, s), "unsupported property");

   vhpiHandleT tool = VHPI_CHECK(vhpi_handle(vhpiTool, NULL));
   FAILS(vhpi_get_str(vhpiFileNameP, tool), "does not have string property");
   VHPI_CHECK(vhpi_get(vhpiRandomSeedP, tool));

   fail_if(strstr((char *)VHPI_CHECK(vhpi_get_str(vhpiFileNameP, root)),
                  "vhpi39.vhd") == NULL);
   fail_if(strstr((char *)VHPI_CHECK(vhpi_get_str(vhpiFileNameP, s)),
                  "vhpi39.vhd") == NULL);

   FAILS(vhpi_get_real(vhpiFloatLeftBoundP, s), "class kind");
   FAILS(vhpi_get_real(vhpiRealValP, s), "invalid real property");
   FAILS(vhpi_get_phys(vhpiPhysLeftBoundP, s), "class kind");
   FAILS(vhpi_get_phys(vhpiPhysPositionP, s), "class kind");
   FAILS(vhpi_get_phys(vhpiPhysValP, s), "class kind");
   FAILS(vhpi_get_phys(vhpiPhysValP, root), "not an object");
   FAILS(vhpi_get_phys(vhpiTimeP, s), "invalid physical property");
}

static void test_values(void)
{
   vhpiCharT buf[64];
   vhpiValueT value = { .format = vhpiObjTypeVal };

   FAILS(vhpi_get_value(root, &value), "cannot get value of");

   value.format = vhpiRealVal;
   FAILS(vhpi_get_value(get("s"), &value), "invalid format");

   value.format = vhpiEnumVecVal;
   FAILS(vhpi_get_value(get("ev"), &value),
         "expecting vhpiSmallEnumVecVal");

   // Each of these reports the size which is needed for the buffer
   static const struct {
      const char  *name;
      vhpiFormatT  format;
      int          size;
   } small[] = {
      { "v",  vhpiLogicVecVal, 8 * sizeof(vhpiEnumT) },
      { "v",  vhpiStrVal,      9 },
      { "v",  vhpiBinStrVal,   9 },
      { "ev", vhpiSmallEnumVecVal, 4 * sizeof(vhpiSmallEnumT) },
      { "tv", vhpiTimeVecVal,  2 * sizeof(vhpiPhysT) },
      { "rv", vhpiRealVecVal,  3 * sizeof(vhpiRealT) },
      { "iv", vhpiIntVecVal,   3 * sizeof(vhpiIntT) },
      { "st", vhpiStrVal,      6 },
      { "e",  vhpiStrVal,      4 },
   };

   for (int i = 0; i < sizeof(small) / sizeof(small[0]); i++) {
      vhpiValueT v = { .format = small[i].format };
      const int need = VHPI_CHECK(vhpi_get_value(get(small[i].name), &v));
      if (need != small[i].size)
         vhpi_assert(vhpiFailure, "size of %s is %d, not %d", small[i].name,
                     need, small[i].size);
   }

   // No string form for these
   value.format  = vhpiStrVal;
   value.value.str = buf;
   value.bufSize = sizeof(buf);
   FAILS(vhpi_get_value(get("x"), &value), "as string");
   FAILS(vhpi_get_value(get("t"), &value), "as string");

   // Setting values
   value.format = vhpiObjTypeVal;
   FAILS(vhpi_put_value(root, &value, vhpiForce), "cannot change value of");
   FAILS(vhpi_put_value(get("s"), &value, vhpiSizeConstraint),
         "only valid for function result");

   value.format = vhpiPtrVal;
   FAILS(vhpi_put_value(get("s"), &value, vhpiForcePropagate),
         "not supported in vhpi_put_value");

   value.format = vhpiStrVal;
   strcpy((char *)buf, "01?");
   value.bufSize = 4;
   FAILS(vhpi_put_value(get("v"), &value, vhpiForcePropagate),
         "invalid logic value '?'");

   strcpy((char *)buf, "0101010101");
   value.bufSize = 11;
   FAILS(vhpi_put_value(get("v"), &value, vhpiForcePropagate),
         "too many values (10)");

   strcpy((char *)buf, "12x");
   value.bufSize = 4;
   FAILS(vhpi_put_value(get("i"), &value, vhpiForcePropagate),
         "invalid integer '12x'");
   FAILS(vhpi_put_value(get("x"), &value, vhpiForcePropagate), "cannot parse");

   value.format = vhpiLogicVal;
   value.value.enumv = 3;
   FAILS(vhpi_put_value(get("s"), &value, vhpiForce), "not supported");
   FAILS(vhpi_put_value(get("s"), &value, vhpiDeposit), "not supported");
   FAILS(vhpi_put_value(get("c"), &value, vhpiForce), "not supported");
}

static void test_callbacks(void)
{
   vhpiTimeT time = { .low = 1 };
   vhpiValueT value = { .format = vhpiObjTypeVal };
   vhpiCbDataT data = {
      .reason = vhpiCbAfterDelay,
      .cb_rtn = dummy_cb,
   };

   FAILS(vhpi_register_cb(&data, 0), "missing time");

   data.reason = vhpiCbValueChange;
   FAILS(vhpi_register_cb(&data, 0), "invalid handle");
   data.obj = get("c");
   FAILS(vhpi_register_cb(&data, 0), "cannot register value callback");

   data.reason = vhpiCbStmt;
   FAILS(vhpi_register_cb(&data, 0), "unsupported reason");

   data.reason = vhpiCbEndOfSimulation;
   FAILS(vhpi_register_cb(&data, 0), "ignoring non-NULL obj");
   data.obj = NULL;
   data.time = &time;
   FAILS(vhpi_register_cb(&data, 0), "ignoring non-NULL time");
   data.time = NULL;
   data.value = &value;
   vhpiHandleT cb;
   FAILS(cb = vhpi_register_cb(&data, vhpiReturnCb), "ignoring non-NULL value");
   fail_if(cb == NULL);

   fail_unless(vhpi_get(vhpiStateP, cb) == vhpiEnable);
   FAILS(vhpi_enable_cb(cb), "must be disabled");
   fail_if(vhpi_disable_cb(cb));
   check_error();
   fail_unless(vhpi_get(vhpiStateP, cb) == vhpiDisable);
   FAILS(vhpi_disable_cb(cb), "must be enabled");
   fail_if(vhpi_enable_cb(cb));
   check_error();
   VHPI_CHECK(vhpi_remove_cb(cb));

   FAILS(vhpi_control(vhpiReset), "vhpiReset not supported");
   FAILS(vhpi_control(9999), "unsupported command");

   vhpiForeignDataT foreign = {
      .kind        = vhpiArchF,
      .libraryName = "lib",
      .modelName   = "model"
   };
   FAILS(vhpi_register_foreignf(&foreign), "kind not supported");
}

static int num_objects = 0, num_errors = 0;

static void probe(vhpiHandleT h, int depth)
{
   // Every property can be asked of every object
   vhpiErrorInfoT info;

   num_objects++;

   for (int p = vhpiAccessP; p <= vhpiNumFieldsP; p++) {
      vhpi_get(p, h);
      num_errors += vhpi_check_error(&info) != 0;
   }

   for (int p = vhpiCaseNameP; p <= vhpiSpecNameP; p++) {
      vhpi_get_str(p, h);
      num_errors += vhpi_check_error(&info) != 0;
   }

   vhpi_get_real(vhpiFloatRightBoundP, h);
   vhpi_get_phys(vhpiPhysRightBoundP, h);

   vhpiCharT buf[256];
   vhpiValueT value = { .format = vhpiObjTypeVal, .bufSize = sizeof(buf) };
   value.value.str = buf;
   vhpi_get_value(h, &value);

   if (depth == 0)
      return;

   static const vhpiOneToOneT one[] = {
      vhpiBaseType, vhpiElemType, vhpiValType, vhpiType, vhpiDesignUnit,
      vhpiPrimaryUnit, vhpiPrefix, vhpiSuffix, vhpiParamDecl
   };

   for (int i = 0; i < sizeof(one) / sizeof(one[0]); i++) {
      vhpiHandleT o = vhpi_handle(one[i], h);
      if (o != NULL) {
         probe(o, depth - 1);
         vhpi_release_handle(o);
      }
   }

   static const vhpiOneToManyT many[] = {
      vhpiDecls, vhpiStmts, vhpiConstraints, vhpiIndexedNames,
      vhpiSelectedNames, vhpiEnumLiterals, vhpiRecordElems, vhpiUnitDecls,
      vhpiParamDecls
   };

   for (int i = 0; i < sizeof(many) / sizeof(many[0]); i++) {
      vhpiHandleT it = vhpi_iterator(many[i], h);
      if (it == NULL)
         continue;

      int count = 0;
      vhpiHandleT o;
      while ((o = vhpi_scan(it))) {
         if (count++ < 20)
            probe(o, depth - 1);
         vhpi_release_handle(o);
      }
   }
}

static void start_of_sim(const vhpiCbDataT *cb_data)
{
   root = VHPI_CHECK(vhpi_handle(vhpiRootInst, NULL));
   check_handle(root);

   test_handles();
   test_relations();
   test_properties();
   test_values();
   test_callbacks();

   probe(root, 3);
   vhpi_printf("%d objects, %d errors", num_objects, num_errors);
   fail_unless(num_objects > 100);
   fail_unless(num_errors > num_objects);
   vhpi_printf("all checks done");
}

void vhpi39_startup(void)
{
   vhpiErrorInfoT info;
   vhpi_handle(vhpiRootInst, NULL);
   fail_unless(vhpi_check_error(&info));
   vhpi_handle_by_name("vhpi39", NULL);
   fail_unless(vhpi_check_error(&info));

   vhpiCbDataT cb_data = {
      .reason = vhpiCbStartOfSimulation,
      .cb_rtn = start_of_sim,
   };
   vhpi_register_cb(&cb_data, 0);
   check_error();
}
