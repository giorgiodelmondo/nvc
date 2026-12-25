// System functions may write to any variable or part of a variable

module systf2_sub;
  reg [7:0] m [0:3];
  real      r;
endmodule

module systf2;
  systf2_sub u ();
  reg [7:0]  m [0:3];
  reg [15:0] v;
  reg [71:0] w;
  reg [3:0]  a, b;
  integer    n, i;

  task check;
    input ok;
    input integer id;
    if (!ok) begin
      $display("FAILED: check %d", id);
      $fatal;
    end
  endtask

  task local_vars;
    reg [7:0]  loc;
    reg [79:0] wide;
    begin
      n = $sscanf("7f 123456789abcdef01234", "%h %h", loc, wide);
      check(loc === 8'h7f, 10);
      check(wide === 80'h123456789abcdef01234, 11);
      n = $sscanf("8", "%d %h", loc, wide);
      check(n === 1, 12);
      check(loc === 8'd8, 13);
      check(wide === 80'h123456789abcdef01234, 14);
    end
  endtask

  initial begin
    i = 2;
    v = 16'hxxxx;
    n = $sscanf("11 22 33 abc 5", "%h %h %h %h %h", m[1], m[i], u.m[3],
                v[11:0], v[15:12]);
    check(n === 5, 1);
    check(m[1] === 8'h11, 2);
    check(m[2] === 8'h22, 3);
    check(u.m[3] === 8'h33, 4);
    check(v === 16'h5abc, 5);
    check(m[0] === 8'hxx, 6);

    n = $sscanf("a5 123456789abcdef012", "%h %h", {a, b}, w);
    check(a === 4'ha && b === 4'h5, 7);
    check(w === 72'h123456789abcdef012, 8);

    n = $sscanf("1x -2", "%h %d", v, i);
    check(v === 16'h001x, 9);
    check(i === -2, 15);

    local_vars;

    // A result with the value 32 is not an error
    n = $sscanf("32", "%d", i);
    if ($clog2(i + 0) !== 5) $fatal;
    $display("PASSED");
  end
endmodule
