// Null items: 1800-2017 sections A.1.2, A.1.4 and A.1.11
;
package nullitem1_pkg;
  ;
  localparam int A = 3;;
  function int g(int x);
    return x + 1;
  endfunction;
endpackage;

typedef int my_t;;

interface nullitem1_if;
  ;
  logic x;
endinterface;

module sub #(parameter string S = "");
  ;
  initial $display("sub %s", S);
endmodule;

module nullitem1;
  ;
  import nullitem1_pkg::*;;
  parameter int W = 8;

  if (W inside {8, 16, 32}) ;
  else $error("W");

  if (W == 3) sub #("a") a();
  else ;

  if (W == 8) begin
    ;
  end
  else begin
    ;
    sub #("b") b();
  end

  if (W == 9) ;
  else if (W == 8) sub #("c") c();
  else ;

  for (genvar i = 0; i < 2; i++) ;

  case (W)
    8: ;
    default: $error("W");
  endcase

  generate
    ;
    if (1) ;
  endgenerate;

  task t;
    $display("task");
  endtask;

  nullitem1_if i();;
  my_t v = 2;

  initial begin
    ;
    #1 t;
    $display("%0d %0d", g(A), v);
    $finish;
  end;
endmodule
;
