// Dynamic arrays are copied by assignments and compared with all elements
module dynarr3;
  typedef struct {
    int         a;
    logic [2:0] b;
  } st_t;

  int          d[], e[], f[], h[] = new[4];
  int          copy[] = h;
  logic        l1[], l2[];
  st_t         p[], q[];
  logic [99:0] w1[], w2[];
  real         r1[], r2[];
  string       s1[], s2[];
  bit          s = 1;
  logic        x;

  function automatic int length(int n);
    int d[];
    d = new[n];
    return d.size();
  endfunction

  function int static_length();
    int d[];
    d = h;
    return d.size();
  endfunction

  initial begin
    if (h.size() != 4) $fatal(1, "initial value");
    if (copy.size() != 4) $fatal(1, "copy of initial value");

    // Assignment
    d = new[3];
    e = d;
    if (e.size() != 3) $fatal(1, "size of copy is %0d", e.size());
    d.delete();
    if (d.size() != 0) $fatal(1, "delete");
    if (e.size() != 3) $fatal(1, "copy changed by delete");

    // Conditional operator
    d = new[2];
    f = s ? d : e;
    if (f.size() != 2) $fatal(1, "left size is %0d", f.size());
    s = 0;
    f = s ? d : e;
    if (f.size() != 3) $fatal(1, "right size is %0d", f.size());
    x = 'x;
    e = new[2];
    f = x ? d : e;
    if (f.size() != 2) $fatal(1, "unknown condition with equal size");

    // Comparison
    if (!(d == e) || !(d === e) || d != e || d !== e) $fatal(1, "equal");
    e = new[5](e);
    if (e.size() != 5) $fatal(1, "new with a value");
    if (d == e || d === e || !(d != e) || !(d !== e))
      $fatal(1, "different size");
    if ((s ? h : e) != e) $fatal(1, "compare with the conditional operator");

    // Queries of an empty array
    d = new[0];
    if ($high(d) !== -1 || $right(d) !== -1) $fatal(1, "high of empty array");
    if ($low(d) !== 0 || $size(d) !== 0) $fatal(1, "low of empty array");

    // Other types of elements
    l1 = new[2];
    l2 = l1;
    if (l1 !== l2) $fatal(1, "logic");
    if ((l1 == l2) !== 1'bx) $fatal(1, "logic with unknown elements");
    p = new[2];
    q = p;
    if (q.size() != 2 || p !== q) $fatal(1, "struct");
    w1 = new[2];
    w2 = w1;
    if (w1 !== w2) $fatal(1, "wide vector");
    r1 = new[2];
    r2 = r1;
    if (r1 != r2) $fatal(1, "real");
    s1 = new[2];
    s2 = s1;
    if (s1 != s2) $fatal(1, "string");
    s2 = new[3](s1);
    if (s1 == s2) $fatal(1, "strings with different size");

    // Local variables
    begin
      int loc[];
      loc = h;
      if (loc.size() != 4) $fatal(1, "static local");
      loc = new[1];
      if (loc.size() != 1 || h.size() != 4) $fatal(1, "not a copy");
    end

    begin
      automatic int loc[] = h;
      loc = new[9](loc);
      #1;
      if (loc.size() != 9) $fatal(1, "automatic local");
    end

    fork
      d = new[7];
    join
    if (d.size() != 7) $fatal(1, "changed in a fork");

    if (length(5) != 5) $fatal(1, "automatic function");
    if (static_length() != 4) $fatal(1, "static function");

    $display("PASSED");
  end
endmodule
