// The names of the members in an assignment pattern are not references
// to variables
package constpat1_pkg;
  typedef struct packed { logic valid; logic [6:0] data; } word_t;
  function automatic word_t pack(input logic [6:0] v);
    word_t r;
    r = '{valid: 1'b1, data: v};
    return r;
  endfunction
  task automatic swap(input word_t a, output word_t b);
    b = '{data: ~a.data, valid: a.valid};
  endtask
endpackage

module constpat1;
  import constpat1_pkg::*;

  typedef struct packed { logic [3:0] hi; logic [3:0] lo; } pair_t;

  function automatic pair_t make(input logic [3:0] v);
    pair_t r;
    r = '{hi: v + 4'd1, lo: v};
    return r;
  endfunction

  localparam pair_t K = make(4'd2);
  localparam word_t P = pack(7'h15);
  logic [K.lo:0] w;
  word_t a, b;

  initial begin
    a = pack(7'h2a);
    swap(a, b);
    if (K === 8'h32 && P === 8'h95 && $bits(w) == 3 && a === 8'haa
        && b === 8'hd5)
      $display("PASSED");
    else
      $display("FAILED %h %h %0d %h %h", K, P, $bits(w), a, b);
    $finish;
  end
endmodule
