// Assignment patterns connected to ports have the type of the port
package pattern8_pack;
  typedef struct packed { logic valid; logic [2:0] code; } cfg_t;
  parameter cfg_t RESET = '{valid: 1'b1, code: 3'd5};
endpackage

module pattern8_sub import pattern8_pack::*;
  #(parameter int N = 2)
  (input cfg_t [N-1:0] cfg, input logic [N-1:0][3:0] v, input cfg_t one,
   output logic ok);
  assign ok = cfg[0] === 4'b1101 && cfg[N-1] === 4'b1101
    && v[0] === 4'd9 && v[N-1] === 4'd9 && one === 4'b0110;
endmodule

module pattern8;
  import pattern8_pack::*;

  logic [2:0] code = 3'd6;
  logic [3:0] ok;

  pattern8_sub u2 (.cfg('{default: RESET}), .v('{default: 4'd9}),
                   .one('{valid: 1'b0, code: code}), .ok(ok[0]));
  pattern8_sub #(3) u3 (.cfg('{default: RESET}), .v('{default: 4'd9}),
                        .one('{1'b0, code}), .ok(ok[1]));
  pattern8_sub u4 ('{RESET, RESET}, '{4'd9, 4'd9}, '{1'b0, 3'd6}, ok[2]);
  pattern8_sub #(1) u5 (.cfg('{0: RESET}), .v('{default: 9}),
                        .one('{default: '0, code: 3'd6}), .ok(ok[3]));

  initial begin
    #1 if (ok !== 4'b1111) $display("FAILED %b", ok);
    code = 3'd1;
    #1 if (ok !== 4'b1100) $display("FAILED %b", ok);
    else $display("PASSED");
  end
endmodule
