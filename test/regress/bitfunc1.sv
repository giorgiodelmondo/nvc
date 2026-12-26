// Bit vector system functions, 1800-2023 section 20.9
module bitfunc1;
  logic [7:0] v;
  bit [7:0] b;
  logic [99:0] w;
  logic s;
  int i;
  typedef struct packed { logic [3:0] a; logic [2:0] b; } st_t;
  st_t st;
  localparam int C1 = $countones(12'hf0f);
  localparam logic O1 = $onehot(4'b0100);
  localparam logic O2 = $onehot0(4'b0110);
  localparam int C2 = $countbits(8'b01xz_1100, 1'b1, 1'bx);
  logic [C1-1:0] sized;
  wire any1 = $onehot(v);
  wire [3:0] cnt;
  assign cnt = $countones(v);
  logic comb;
  always_comb comb = $onehot0(v[3:0]) && !$isunknown(v);
  int errors = 0;

  task check(input logic ok, input int n);
    if (ok !== 1'b1) begin
      $display("FAILED %0d", n);
      errors++;
    end
  endtask

  function automatic int ref_count(input logic [99:0] x);
    ref_count = 0;
    for (int k = 0; k < 100; k++)
      if (x[k] === 1'b1) ref_count++;
  endfunction

  initial begin
    check(C1 == 8 && O1 === 1 && O2 === 0 && C2 == 4 && $bits(sized) == 8, 1);
    v = 8'b0110_0010;
    #1;
    check($countones(v) == 3 && !$onehot(v) && $onehot0(8'd0), 2);
    check(cnt === 3 && any1 === 0 && comb === 1, 3);
    v = 8'b0001_0000;
    #1;
    check($onehot(v) === 1 && $onehot0(v) === 1 && any1 === 1 && cnt === 1, 4);
    v = 0;
    #1;
    check($onehot(v) === 0 && $onehot0(v) === 1 && any1 === 0 && comb === 1, 5);
    // Unknown bits do not count as one
    v = 8'b1xz0_0000;
    #1;
    check($onehot(v) === 1 && $onehot0(v) === 1 && $countones(v) === 1, 6);
    check($countbits(v, 1'bx) == 1 && $countbits(v, 1'bz) == 1
          && $countbits(v, 1'b0) == 5 && $countbits(v, 'x, 'z) == 2
          && $countbits(v, '0, '1, 'x, 'z) == 8 && $countbits(v, '1, 1'b1) == 1, 7);
    check(comb === 0, 8);
    v = 'x;
    check($onehot(v) === 0 && $onehot0(v) === 1 && $countones(v) === 0, 9);
    b = 8'h81;
    check($countones(b) == 2 && !$onehot(b) && !$onehot0(b), 10);
    s = 1;
    check($onehot(s) && $onehot0(s) && $countones(s) == 1, 11);
    s = 0;
    check(!$onehot(s) && $onehot0(s) && $countones(s) == 0, 12);
    i = -1;
    check($countones(i) == 32 && !$onehot(i), 13);
    i = 32'h8000_0000;
    check($countones(i) == 1 && $onehot(i), 14);
    st = '{a: 4'b1010, b: 3'b001};
    check($countones(st) == 3 && $countones(st.a) == 2 && $onehot(st.b), 15);
    check($countones({v[0], 3'b111}) == 3 && $countones(b[7:4]) == 1, 16);
    for (int k = 0; k < 100; k++) begin
      w = 100'd1 << k;
      check($onehot(w) && $onehot0(w) && $countones(w) == 1, 100 + k);
      w[(k + 37) % 100] = 1;
      check(!$onehot(w) && !$onehot0(w) && $countones(w) == 2, 200 + k);
      w = {$urandom, $urandom, $urandom, $urandom};
      check($countones(w) == ref_count(w), 300 + k);
    end
    w = '1;
    check($countones(w) == 100 && $countbits(w, 1'b0) == 0, 17);
    if (errors == 0)
      $display("PASSED");
    $finish;
  end
endmodule
