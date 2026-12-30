module dpi8;
  import "DPI-C" function int dpi5_bit(inout bit a[]);
  import "DPI-C" function int dpi5_logic(inout logic a[]);
  import "DPI-C" function void dpi5_vec(inout bit [39:0] a[],
                                        inout logic [39:0] b[]);
  import "DPI-C" function void dpi5_select(inout bit [32:0] b,
                                           inout logic [32:0] l, input int n);
  import "DPI-C" function void dpi5_wrong(inout bit a[]);

  bit b1[], b2[3:-1], b3[2:4];
  logic l1[], l2[4:1];
  bit [39:0] bv[2:1];
  logic [39:0] lv[2:1];
  bit [32:0] rb;
  logic [32:0] rl;
  int errors = 0;

  task check(string name, string got, string expect);
    if (got != expect) begin
      $display("FAILED -- %s got %s expected %s", name, got, expect);
      errors++;
    end
  endtask

  initial begin
    b1 = '{1, 0, 1, 1, 0};
    check("bit 1", $sformatf("%0d", dpi5_bit(b1)), "3");
    check("bit 2", $sformatf("%p", b1), "'{0,1,0,0,1}");
    b2 = '{1, 1, 1, 0, 1};
    check("bit 3", $sformatf("%0d", dpi5_bit(b2)), "4");
    check("bit 4", $sformatf("%p", b2), "'{0,0,0,1,0}");
    l1 = '{0, 1, 'x, 'z};
    check("logic 1", $sformatf("%0d", dpi5_logic(l1)), "2");
    check("logic 2", $sformatf("%p", l1), "'{1'bz,1'bx,1,0}");
    l2 = '{1, 0, 'z, 'x};
    check("logic 3", $sformatf("%0d", dpi5_logic(l2)), "2");
    check("logic 4", $sformatf("%p", l2), "'{1'bx,1'bz,0,1}");

    bv = '{40'h12_3456789a, 40'hff_00000001};
    lv = '{40'hab_cdef0123, 40'hx0_0000000z};
    dpi5_vec(bv, lv);
    check("vec 1", $sformatf("%h", bv[2]), "abcdef0123");
    check("vec 2", $sformatf("%h", bv[1]), "0000000000");
    check("vec 3", $sformatf("%h", lv[2]), "1X3456789a");
    check("vec 4", $sformatf("%b", lv[1][39:32]), "1111xxxx");

    rb = 33'h1_00000003;
    rl = {1'bz, 31'b1, 1'bx};
    dpi5_select(rb, rl, 33);
    check("select 1", $sformatf("%h", rb), "180000001");
    check("select 2", $sformatf("%b", rl), {"xz", {30{"0"}}, "1"});

    dpi5_wrong(b3);

    if (errors == 0)
      $display("PASSED");
  end
endmodule
