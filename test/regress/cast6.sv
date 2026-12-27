// The operand of a cast has the width of the result, as in an assignment
package cast6_pkg; typedef logic [15:0] w_t; typedef struct packed {logic [7:0] h, l;} s_t; typedef enum logic [15:0] {E0, E1} e_t;
 function automatic logic [15:0] mul(input logic [7:0] a, b); return 16'(a * b); endfunction endpackage
import cast6_pkg::*;
module cast6;
  logic [7:0] a = 200, b = 100, z8 = 8'b1x0z_0011; logic signed [7:0] sa = -100, sb = 90; bit [7:0] ba = 250, bb = 10; logic c = 1; real r = 2.5; logic [3:0] n = 9;
  logic [63:0] q = '1; logic [99:0] h; int i = -5; string s;
  localparam logic [7:0] P = 200; localparam logic [15:0] K1 = 16'(P * P), K2 = w_t'(P + P); localparam int K3 = int'(P - 8'd201); localparam bit [8:0] K4 = 9'(P << 1);
  logic [15'(P*2)-1:0] arr;
  logic [15:0] w; wire [15:0] cw = 16'(a * b); assign w = w_t'(a + b);
  wire [2:0] ps = 3'(c + c); logic [15:0] cb; always_comb cb = 16'(a << n);
  function automatic logic [8:0] f(logic [7:0] x, y); return 9'(x + y); endfunction
  initial begin
    #1 $display("add %h %h %h %h", 9'(a + b), 16'(a + b), w_t'(a + b), int'(b - a));
    $display("mul %h %h %h %h", 16'(a * b), w_t'(a * b), 32'(a * b), 64'(a * b));
    $display("un %h %h %h %h %h", 16'(~a), 16'(-a), 16'(+a), 16'(!a), 16'(&a));
    $display("shift %h %h %h %h %h", 16'(a << 4), 16'(a >> 4), 16'(sa >>> 2), 16'(sa << 3), 16'(a <<< n));
    $display("signed %h %h %h %h %h", 16'(sa + sb), 16'(sa * sb), 16'(sa - sb), int'(sa - sb), 16'(sa + a));
    $display("sdiv %h %h %h %h", 16'(sa / 8'sd3), 16'(sa % 8'sd7), 16'(a / b), 16'(sa / sb));
    $display("cond %h %h %h", 16'(c ? a + b : a), 16'(c ? sa : sb), 16'(c ? sa : b));
    $display("cat %h %h %h", 16'({a + b}), 16'({a, b} + 16'hffff), 20'({a, b} * 2));
    $display("cmp %h %h %h", 16'(a > b), 16'(a + b > 8'd50), 16'((a + b) == 8'd44));
    $display("bit %h %h %h", 9'(ba + bb), int'(ba + bb), 16'(ba * bb));
    $display("narrow %h %h %h", 4'(a + b), 8'(16'd300 + a), 4'(sa));
    $display("x %b %b %b", 16'(z8), 16'(z8 + a), 16'(z8 | a));
    $display("nest %h %h %h", 16'(9'(a + b) + 1), 16'(8'(a + b) + a), 32'(16'(a * b) * 16'(a * b)));
    $display("type %h %h %h %h", s_t'(a * b), e_t'(a + b), longint'(a * b), byte'(a + b));
    $display("wide %h %h", 100'(q + 1), 100'(q * q));
    $display("real %f %f %0d %0d", real'(a + b), real'(sa + sb), int'(r * 2), int'(r + a));
    $display("sign %h %h %h", 16'(signed'(a) + sb), 16'(unsigned'(sa) + sb), 16'($signed(a) >>> 1));
    $display("ctx %h %h %h", 20'(16'(a * b) * 16'(a)), 9'(a + b) + 12'd1, {9'(a + b)});
    $display("par %h %h %h %h %0d", K1, K2, K3, K4, $bits(arr));
    $display("assign %h %h %h %h %h %h", w, cw, ps, cb, f(a, b), mul(a, b));
    $display("pow %h %h", 16'(a ** 2), 16'(8'd2 ** 8'd9)); $display("sz %0d %0d", $bits(16'(a + b)), $bits(16'(a)));
    h = 100'(a - b - a); $display("%h", h); i = int'(n - 4'd10); $display("%h", i); $display("%h", 12'(a[3:0] + b[7:4] + n)); $display("%h", 16'(i + a));
    a = 1; #1 $display("upd %h %h %h", w, cw, cb); if (9'(a + 8'hff)) $display("true"); case (9'(a + 8'hff)) 9'h100: $display("case ok"); default: $display("case bad"); endcase
    $finish;
  end
endmodule
