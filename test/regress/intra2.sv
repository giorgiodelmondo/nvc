`timescale 1ns/100ps
module intra2;
  typedef struct {int x; string s;} us_t; typedef struct packed {logic [3:0] h, l;} ps_t; typedef enum {A, B, C} e_t;
  logic clk = 0; always #5 clk = ~clk;
  int a = 0, i = 0, n = 2; logic [7:0] v = 0, w; logic [3:0] hi, lo; us_t u = '{1, "one"}, u2; ps_t p; e_t e; string s = "aa", s2; real r = 1.5, r2; int arr[4] = '{1,2,3,4}, brr[4], mat[2][3]; event ev; time tm; logic [3:0][7:0] pk = 0; logic signed [7:0] sg;
  always @(ev) $display("ev %0t", $time);
  initial begin
    #1; v = 8'hab; 
    fork begin #1 v = 8'hcd; u.x = 2; s = "bb"; r = 2.5; i = 3; arr[1] = 9; end join_none
    w = #2 v; $display("w=%h", w); {hi, lo} = #2 v + 1; $display("%h %h", hi, lo); v[5:2] = #2 w; $display("%h", v); v[i] = #2 ~v[i]; $display("%h", v); v[i +: 2] = @(posedge clk) 2'b01; $display("%h", v);
    u2 = #2 u; $display("%0d %s", u2.x, u2.s); p = @(negedge clk) '{h: 3, l: i}; $display("%h", p); p.l = #1 p.h; $display("%h", p); e = #1 C; $display("%0d", e); s2 = @(clk) s; $display("%s", s2); r2 = #1.26 r; $display("%f %f", r2, $realtime);
    brr = #1 arr; $display("%0d %0d", brr[1], brr[3]); mat[1] = #1 '{7, 8, 9}; $display("%0d %0d", mat[1][0], mat[1][2]); mat[1][i - 2] = #1 mat[1][2]; $display("%0d", mat[1][1]); a = repeat (3) @(posedge clk) i + 1; $display("%0d %0t", a, $time); a = repeat (0) @(posedge clk) 55; $display("%0d %0t", a, $time); 
  end
  initial #300 $finish;
endmodule
