// Names of an enumeration with unknown values and the type of an element of
// an array
module enum9;
  typedef enum logic [1:0] {
    ZERO  = 2'd0,
    THREE = 2'd3,
    XX    = 2'bxx,
    ZZ    = 2'bzz,
    X1    = 2'bx1,
    HIGH1 = 2'bz1
  } e_t;

  e_t          e;
  int          a[3] = '{5, 2, 9};
  int unsigned u[$] = '{3, 1};
  byte         b[2];

  initial begin
    e = XX;
    if (e !== 2'bxx || e.name() != "XX") $fatal(1, "got %b", e);
    e = THREE;
    if (e.name() != "THREE") $fatal(1, "got %s", e.name());
    e = e.next();
    if (e !== 2'bxx) $fatal(1, "got %b", e);
    case (2'bzz)
      XX: $fatal(1, "wrong item");
      ZZ: ;
      default: $fatal(1, "no item");
    endcase

    if ($typename(a.max) != "int$[$]") $fatal(1, "got %s", $typename(a.max));
    if ($typename(u.min) != "int unsigned$[$]")
      $fatal(1, "got %s", $typename(u.min));
    if ($typename(b.unique) != "byte$[$]")
      $fatal(1, "got %s", $typename(b.unique));
    u = a.find with (item > 4);
    if (u.size() != 2) $fatal(1, "got %0d", u.size());

    $display("PASSED");
  end
endmodule
