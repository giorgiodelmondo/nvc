// Force and release of whole unpacked arrays
module force6;
  parameter N = 3;
  logic [6:0] m [N - 1:0];
  bit [3:0]   b [2][3];
  integer     n [1:2];
  wire [3:0]  w [2];
  int         errors = 0;

  assign w[0] = 4'h3;
  assign w[1] = m[1][3:0];

`define check(got, want) \
  if ((got) !== (want)) begin \
    $display("line %0d: %h instead of %h", `__LINE__, got, want); \
    errors++; \
  end

  initial begin
    foreach (m[i]) m[i] = 7'h11 * (i + 1);
    foreach (b[i, j]) b[i][j] = i * 3 + j;
    n[1] = -1;
    n[2] = 'x;
    #1;
    `check(w[1], 4'h2);

    force m = '{default:(0)};
    force b = '{default:9};
    force w = '{default:'1};
    #1;
    foreach (m[i]) `check(m[i], 7'h00);
    foreach (b[i, j]) `check(b[i][j], 4'h9);
    `check(w[0], 4'hf);
    `check(w[1], 4'hf);

    // Assignments have no effect on forced elements
    m[0] = 1;
    m[2] <= 2;
    b[1][2] = 1;
    #1;
    foreach (m[i]) `check(m[i], 7'h00);
    `check(b[1][2], 4'h9);

    // Variables keep the forced value and nets return to the driven one
    release m;
    release b;
    release w;
    #1;
    foreach (m[i]) `check(m[i], 7'h00);
    `check(b[1][2], 4'h9);
    `check(w[0], 4'h3);
    `check(w[1], 4'h0);

    foreach (m[i]) m[i] = i + 5;
    b[1][2] = 4;
    #1;
    foreach (m[i]) `check(m[i], 7'(i + 5));
    `check(b[1][2], 4'h4);

    // Hold the current value
    force m = m;
    force n = n;
    #1;
    foreach (m[i]) m[i] = 0;
    n[1] = 3;
    n[2] = 4;
    #1;
    foreach (m[i]) `check(m[i], 7'(i + 5));
    `check(n[1], -1);
    `check(n[2], 32'bx);
    release m;
    release n;
    m[2] = 1;
    n[2] = 4;
    #1;
    `check(m[2], 7'h01);
    `check(m[1], 7'h06);
    `check(n[2], 4);
    `check(n[1], -1);

    if (errors == 0)
      $display("PASSED");
    else
      $display("FAILED: %0d errors", errors);
  end
endmodule
