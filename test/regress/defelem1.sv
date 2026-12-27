// Default value of an assignment pattern with the type of the elements
package pk; typedef struct packed {logic [3:0] a; logic b;} e_t; typedef struct packed {logic v; e_t [1:0] e; logic [1:0][3:0] n;} o_t; endpackage
module defelem1; import pk::*;
  localparam e_t Z = '{a: 4'd9, b: 1'b1};
  localparam e_t [2:0] LP = '{default: Z};
  typedef logic [1:0][3:0] v_t;
  typedef enum logic [1:0] {A, B, C} en_t;
  typedef struct packed {en_t x; logic [2:0] y;} es_t;
  e_t [1:0][2:0] m, m2, m3; e_t u [3]; e_t [1:0] uu [2]; v_t [2:0] vv; v_t vi = 8'h5a;
  o_t o, o2, o3; es_t [1:0] es, es2; e_t [1:0] p, q, r, s, pr; e_t [3:0] four;
  function automatic e_t mk(input logic [3:0] a); return '{a: a, b: 1'b0}; endfunction
  int bad = 0;
  task chk(int n, logic ok); if (!ok) $fatal(1, "check %0d", n); endtask
  logic clk = 0; e_t [1:0] ff; always_ff @(posedge clk) ff <= '{default: Z};
  initial begin
    chk(1, LP === {3{5'b10011}});
    m = '{default: Z}; chk(2, m === {6{5'b10011}});
    m2 = '{default: '{default: Z}}; chk(3, m2 === {6{5'b10011}});
    m3 = '{1: '{default: Z}, 0: '{0: '{4'd1, 1'b0}, default: '{a: 4'd2, b: 1'b1}}}; chk(4, m3 === {{3{5'b10011}}, 5'b00101, 5'b00101, 5'b00010});
    u = '{default: Z}; chk(5, u[0] === 5'b10011 && u[2] === 5'b10011);
    uu = '{default: Z}; chk(6, uu[0] === {2{5'b10011}} && uu[1] === {2{5'b10011}});
    vv = '{default: vi}; chk(7, vv === {3{8'h5a}});
    vv = '{default: 4'h7}; chk(8, vv === {6{4'h7}});
    o = '{v: 1'b1, e: '{default: Z}, n: '{default: 4'h3}}; chk(9, o === {1'b1, {2{5'b10011}}, 8'h33});
    o2 = '{default: 0}; chk(10, o2 === '0);
    o3 = '{v: 1'b0, default: 1'b1}; chk(11, o3 === {1'b0, {2{5'b00011}}, 8'h11});
    es = '{default: es_t'{B, 3'd5}}; chk(12, es === {2{5'b01101}});
    es2 = '{default: '{x: C, y: 3'd1}}; chk(13, es2 === {2{5'b10001}});
    p = '{default: mk(4'd6)}; chk(14, p === {2{5'b01100}});
    q = '{default: p[1]}; chk(15, q === {2{5'b01100}});
    r = '{1: Z, default: 1'b0}; chk(16, r === {5'b10011, 5'b0});
    s = '{default: e_t'(5'b11101)}; chk(17, s === {2{5'b11101}});
    four = '{4{Z}}; chk(18, four === {4{5'b10011}});
    pr = '{default: o.e[0]}; chk(19, pr === {2{5'b10011}});
    p = '{default: '0}; chk(20, p === '0); p = '{default: 'x}; chk(21, p === 'x);
    clk = 1; #1 chk(22, ff === {2{5'b10011}});
    p = (bad == 0) ? '{default: Z} : '0; chk(23, p === {2{5'b10011}});
    $display("PASSED"); $finish;
  end
endmodule
