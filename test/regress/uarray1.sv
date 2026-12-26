// Operations on whole unpacked arrays

module uarray1_sub #(parameter int N = 2)
    (input logic [7:0] d [N], output logic [7:0] q [N]);
  always_comb q = d;
endmodule

module uarray1;
  typedef logic [7:0] arr_t [4];

  int fails = 0;
  task check(input logic [63:0] got, want, input int n);
    if (got !== want) begin
      $display("FAILED %0d: got %h want %h", n, got, want);
      fails++;
    end
  endtask

  logic [7:0] a [4], b [4], c [4], up [3:0];
  logic [7:0] m [2][3], n [2][3], row [3];
  logic [1:0][7:0] pk [2];
  logic one [4], two [4];
  int ia [3];
  bit [3:0] tb [2];
  arr_t init = '{1, 2, 3, 4};
  logic clk = 0;

  // Nets, continuous assignments and ports
  wire [7:0] w [4];
  wire [7:0] s [2];
  wire [7:0] v [4] = init;
  assign w = a;
  uarray1_sub u (.d(a[1:2]), .q(s));

  // More elements than bits in a machine word
  logic [31:0] mem [4096], copy [4096];
  always_ff @(posedge clk) mem <= '{default: 32'h5};

  localparam logic [7:0] K [4] = '{7, 8, 9, 10};

  initial begin
    // Assignment and comparison
    a = '{1, 2, 3, 4}; b = a;
    check(b[0], 1, 1); check(b[3], 4, 2);
    check(a == b, 1, 3); check(a != b, 0, 4);
    b[1] = 9;
    check(a == b, 0, 5); check(a === b, 0, 6); check(a !== b, 1, 7);
    #1 check(w[0], 1, 8); check(w[3], 4, 9);
    check(s[0], 2, 10); check(s[1], 3, 11); check(v[2], 3, 12);

    // The first element is that of the left bound
    up = a; check(up[3], 1, 13); check(up[0], 4, 14);

    // Patterns
    a <= '{default: 5}; c = '{0: 7, default: 1};
    #1 check(a[0], 5, 15); check(a[3], 5, 16);
    check(c[0], 7, 17); check(c[2], 1, 18);
    a = '{a[1], b[1], a[3], 1};
    check({a[0], a[1], a[2], a[3]}, 32'h05090501, 19);
    a = '{4{8'h7}}; check(a[3], 7, 20);
    a = '{2{8'h3, 8'h4}}; check({a[0], a[1], a[3]}, 24'h030404, 21);
    ia = '{default: -5}; ia[1]++; check(ia[1], -4, 22);
    pk = '{default: 5}; check(pk[1], 16'h0505, 23);

    // Slices
    a = '{1, 2, 3, 4}; b = '{5, 6, 7, 8};
    a[0:1] = b[2:3]; check({a[0], a[1], a[2]}, 24'h070803, 24);

    // More than one dimension
    m = '{'{1, 2, 3}, '{4, 5, 6}}; n = m; row = m[1];
    check({row[0], row[2]}, 16'h0406, 25);
    n[1] = m[0]; check(n[1][2], 3, 26); check(m == n, 0, 27);

    // Conditional operator
    a = 1 ? b : c; check(a[0], 5, 28);
    a = clk ? b : '{default: 9}; check(a[2], 9, 29);

    // Unknown values and two-state elements
    one = '{0, 1, 1'bx, 1'bz}; two = one;
    check({two[0], two[1], two[2], two[3]}, 4'b01xz, 30);
    check(one == two, 1'bx, 31); check(one === two, 1, 32);
    tb = '{4'b1x0z, 3}; check(tb[0], 4'b1000, 33);

    // Array parameters
    a = K; check(a[3], 10, 34); check(a == K, 1, 35);

    // Large arrays
    clk = 1; #1 copy = mem; copy[4095] = 6;
    check(copy[4094], 5, 36); check(copy == mem, 0, 37);
    copy[4095] = 5; check(copy == mem, 1, 38);

    // Force and release
    force a = '{6, 7, 8, 9}; #1 check(w[1], 7, 39);
    a = '{default: 0}; check(a[3], 9, 40);
    release a; a = '{default: 0}; check(a[3], 0, 41);

    if (fails == 0) $display("PASSED");
  end
endmodule
