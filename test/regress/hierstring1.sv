// Variables and functions of type string in other instances
module hierstring1_sub;
  string name = "sub";
  int    code = 97;

  function string describe(int n);
    return $sformatf("%s-%0d", name, n);
  endfunction

  function int next(int n);
    return n + 1;
  endfunction
endmodule

module hierstring1;
  hierstring1_sub u ();

  string s, t;

  initial begin
    #1;
    s = u.name;
    if (s != "sub") $fatal(1, "got %s", s);
    s = u.describe(5);
    if (s != "sub-5") $fatal(1, "got %s", s);
    s = {u.name, "/", u.describe(7)};
    if (s != "sub/sub-7") $fatal(1, "got %s", s);
    if (u.name != "sub") $fatal(1, "not equal");
    if (!(u.describe(1) == "sub-1")) $fatal(1, "not equal");

    u.name = "abc";
    t = u.name;
    if (t != "abc") $fatal(1, "got %s", t);
    s = (t.len() == 3) ? u.name : "none";
    if (s != "abc") $fatal(1, "got %s", s);

    // Integral values need a cast
    s = string'(u.code);
    if (s != "a") $fatal(1, "got %s", s);
    s = string'(u.next(97));
    if (s != "b") $fatal(1, "got %s", s);
    if (u.next(u.code) != 98) $fatal(1, "got %0d", u.next(u.code));

    $display("PASSED");
  end
endmodule
