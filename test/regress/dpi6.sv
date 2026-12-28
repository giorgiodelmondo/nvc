module dpi6;
  // The memory of the values must not be freed during a call
  import "DPI-C" dpi2_logic = function void vec(logic [199:0] a, output logic [199:0] b,
                                                inout logic [199:0] c, input int n);
  import "DPI-C" function void dpi3_vec(inout logic [99:0] a[]);
  import "DPI-C" function void dpi3_string(inout string a[]);

  logic [199:0] a, b, c;
  logic [99:0] d[];
  string s[];

  initial begin
    a = 1;
    d = new[20];
    s = '{"x", "y"};
    for (int i = 0; i < 5000; i++) begin
      vec(a, b, c, 200);
      assert (b === ~a && c === a) else $fatal(1, "wrong value %h %h", a, b);
      a = {a[198:0], a[199]} ^ i;
      foreach (d[j])
        d[j] = {68'h123456789abcdef01, 32'(i * j)};
      dpi3_vec(d);
      foreach (d[j])
        assert (d[j][95:0] === {64'h23456789abcdef01, 32'(i * j) ^ 32'hff})
          else $fatal(1, "wrong element %0d %h", j, d[j]);
      s = '{"x", $sformatf("%0d", i % 10)};
      dpi3_string(s);
      assert (s[0] == "x0" && s[1] == $sformatf("%0d1", i % 10));
    end
    $display("PASSED");
  end
endmodule
