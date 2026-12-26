// Type parameters, nested interfaces and clocked handshake
package intf3_pack;
  typedef struct packed { logic [3:0] op; logic [7:0] data; } req_t;
  typedef enum logic [1:0] { IDLE, RUN, DONE } state_t;
endpackage

interface stream #(parameter type T = logic, parameter int N = 2)
  (input logic clk, input logic rst_n);

  T     data;
  T     hist [N];
  logic valid, ready;
  int   cnt;

  modport src(output data, valid, input ready, clk, rst_n);
  modport dst(input data, valid, clk, rst_n, hist, output ready);

  always_ff @(posedge clk) begin
    if (!rst_n)
      cnt <= 0;
    else if (valid && ready) begin
      cnt <= cnt + 1;
      hist[0] <= data;
      for (int i = 1; i < N; i++) hist[i] <= hist[i-1];
    end
  end

  function automatic bit fire();
    return valid && ready;
  endfunction
endinterface

interface both_if(stream a, stream b);
  logic both;
  assign both = a.valid & b.valid;
endinterface

interface wrap import intf3_pack::*; (input logic clk);
  stream #(.T(state_t)) in(clk, 1'b1);
  state_t cur;
  assign cur = in.data;
endinterface

module producer import intf3_pack::*; (stream.src s);
  req_t r;
  assign s.data = r;
  always_ff @(posedge s.clk or negedge s.rst_n) begin
    if (!s.rst_n) begin
      r <= '0;
      s.valid <= 0;
    end
    else begin
      s.valid <= 1;
      if (s.valid && s.ready) begin
        r.op <= r.op + 1;
        r.data <= r.data + 3;
      end
    end
  end
endmodule

module consumer(stream.dst s, output logic [7:0] sum);
  always_ff @(posedge s.clk or negedge s.rst_n) begin
    if (!s.rst_n) begin
      sum <= 0;
      s.ready <= 0;
    end
    else begin
      s.ready <= ~s.ready;
      if (s.valid & s.ready) sum <= sum + s.data.data;
    end
  end
endmodule

module intf3;
  import intf3_pack::*;
  logic       clk = 0, rst_n = 0;
  logic [7:0] sum;

  always #5 clk = ~clk;

  stream #(.T(req_t), .N(3)) ch(.*);
  stream #(.T(req_t)) ch2(clk, rst_n);
  producer p(.s(ch));
  consumer c(.s(ch), .sum);
  both_if  pp(ch, ch2);
  wrap     ww(clk);

  assign ch2.valid = 1;
  assign ww.in.data = RUN;

  initial begin
    #12 rst_n = 1;
    #100 $display("%0d %h %h %h", ch.cnt, sum, ch.data, ch.hist[2]);
    $display("%0d %b", ch.data.op, pp.both);
    $display("%s %b", ww.cur.name(), ch.fire());
    $finish;
  end
endmodule
