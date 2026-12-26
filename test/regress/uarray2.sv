// Unpacked arrays in subroutines and local variables

package uarray2_pkg;
  typedef logic [7:0] arr_t [4];
  function automatic arr_t rev(input arr_t a);
    foreach (a[i]) rev[i] = a[3 - i];
  endfunction
endpackage

module uarray2;
  import uarray2_pkg::*;

  int fails = 0;
  task check(input logic [63:0] got, want, input int n);
    if (got !== want) begin
      $display("FAILED %0d: got %h want %h", n, got, want);
      fails++;
    end
  endtask

  function automatic int sum(input logic [7:0] a [4]);
    sum = 0;
    foreach (a[i]) sum += a[i];
  endfunction

  function automatic arr_t inc(arr_t a);
    foreach (a[i]) a[i]++;
    return a;
  endfunction

  function automatic arr_t gen(int first);
    foreach (gen[i]) gen[i] = first + i;
  endfunction

  task automatic swap(inout logic [7:0] a [4], input int i, j);
    logic [7:0] t [4];
    t = a; a[i] = t[j]; a[j] = t[i];
  endtask

  task fill(output arr_t a, input int v);
    a = '{default: v};
  endtask

  task last;
    input [7:0] x [0:3];
    input time t [2];
    output [7:0] y;
    y = x[3] + t[1];
  endtask

  localparam int SUM = sum('{1, 2, 3, 4});

  arr_t g;
  int i;
  logic [127:0] wide [3];

  initial begin
    automatic arr_t l = '{1, 2, 3, 4};
    automatic logic [7:0] r [2][4];
    automatic logic [99:0] wl [3];

    check(SUM, 10, 1); check(sum('{default: 6}), 24, 2);
    g = l; swap(g, 0, 3);
    check(g[0], 4, 3); check(g[3], 1, 4); check(sum(g), 10, 5);
    g = inc(rev(l)); check({g[0], g[3]}, 16'h0502, 6);
    fill(g, 6); check({g[0], g[3]}, 16'h0606, 7);
    g = gen(10); check(g[2], 12, 8);

    r[0] = g; r[1] = l;
    check(r[0][0], 10, 9); check(r[1][3], 4, 10);
    r[1][2] = 77; g[0:1] = r[1][2:3];
    check({g[0], g[1], g[2]}, {8'd77, 8'd4, 8'd12}, 11);
    l[1:2] = '{8, 9}; check({l[0], l[1], l[2], l[3]}, 32'h01080904, 12);

    // Out of range
    i = 7; r[i] = g; check(r[1][0], 1, 13); check(r[0][3], 13, 14);
    l = r[i]; check(l[0], 8'hxx, 15);
    l[i] = 1; check(l[i], 8'hxx, 16);

    // Elements longer than a machine word
    wide = '{0: 1, 2: 128'hdeadbeef0123456789, default: '1};
    foreach (wl[k]) wl[k] = wide[k];
    check(wl[1][99:60], 40'hffffffffff, 17);
    check(wl[2][71:8], 64'hdeadbeef01234567, 18);

    last(g, '{1, 2}, r[0][0]); check(r[0][0], 15, 19);

    if (fails == 0) $display("PASSED");
  end
endmodule
