module incdec1;
  int fails = 0;

  task automatic check(input logic [63:0] got, input logic [63:0] want,
                       input int id);
    if (got !== want) begin
      $display("FAILED %0d: got %h want %h", id, got, want);
      fails++;
    end
  endtask

  function automatic int sum(input int n);
    sum = 0;
    while (n > 0) sum += n--;
  endfunction

  localparam int S = sum(4);

  logic [7:0] u8;
  logic signed [7:0] s8;
  logic [3:0] arr [0:3];
  logic [7:0] vec;
  struct packed { logic [3:0] hi, lo; } st;
  int i, j, k;
  real r;
  bit [99:0] big;

  initial begin
    check(S, 10, 1);

    // Statements
    i = 5; ++i; check(i, 6, 2);
    --i; check(i, 5, 3);
    i++; i--; check(i, 5, 4);

    // Prefix gives the new value and postfix the old
    i = 5; j = i++; check(j, 5, 5); check(i, 6, 6);
    j = ++i; check(j, 7, 7); check(i, 7, 8);
    j = i--; check(j, 7, 9); j = --i; check(j, 5, 10);

    // The operation is done in the width of the operand
    u8 = 8'hff; j = u8++; check(j, 255, 11); check(u8, 0, 12);
    j = --u8; check(j, 255, 13);
    u8 = 8'hff; j = ++u8 + 1; check(j, 1, 14);
    s8 = -128; j = --s8; check(j, 127, 15);
    s8 = -1; j = s8--; check(j, -1, 16);
    // An operand of an unsigned expression is extended with zeros
    s8 = -1; j = s8++ + 1'b0; check(j, 32'h000000ff, 17);
    // Context reaches through unary operators
    u8 = 8'h00; j = ~(u8++); check(j, -1, 18);

    // Selects as operands
    foreach (arr[a]) arr[a] = a;
    i = 1;
    check(arr[i]++, 1, 19); check(arr[1], 2, 20);
    check(arr[i++], 2, 21); check(i, 2, 22);
    check(arr[++i], 3, 23); check(i, 3, 24);
    vec = 8'h3f; check(vec[3:0]++, 4'hf, 25); check(vec, 8'h30, 26);
    vec[0]++; check(vec, 8'h31, 27);
    st = 8'h1f; check(++st.lo, 0, 28); check(st, 8'h10, 29);

    // Index of an ordinary target is evaluated once
    i = 0; arr[i++] = 9; check(i, 1, 30); check(arr[0], 9, 31);
    i = 0; vec = 0; vec[i++ +: 2] = 2'b11; check(i, 1, 32); check(vec, 3, 33);
    i = 0; vec = 8'b10; check(vec[i++ +: 2], 2, 34); check(i, 1, 35);

    // Not evaluated when the result is already known
    i = 0; j = 0;
    if (i != 0 && j++ == 0) k = 1; check(j, 0, 36);
    if (i == 0 || j++ == 0) k = 1; check(j, 0, 37);
    k = i ? j++ : i++; check(j, 0, 38); check(i, 1, 39);

    // Unknown operand
    u8 = 8'hx1; u8++; check(u8, 8'hxx, 40);

    r = 1.5; r++; if (r != 2.5) begin $display("FAILED 41"); fails++; end
    if (r-- != 2.5 || r != 1.5) begin $display("FAILED 42"); fails++; end
    big = '1; big++; check(big == 0, 1, 43); --big; check(&big, 1, 44);

    // As an argument
    i = 3; check(i++, 3, 45); check(i, 4, 46);

    if (fails == 0) $display("PASSED");
  end
endmodule
