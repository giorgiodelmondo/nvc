// The type of an object in an interface depends on the parameters
interface bus_if #(parameter type T = bit, parameter W = 1);
  T item;
  logic [W-1:0] data;
endinterface

module child(bus_if p);
  localparam type I = type(p.item);
  typedef type(p.data) data_t;
  data_t d;
  type(p.item) x;
  initial begin
    d = '1;
    x = '1;
    if ($bits(I) == 8 && $bits(data_t) == 5 && d === 5'h1f && x === 8'hff)
      $display("PASSED");
    else
      $display("FAILED %0d %0d %b %b", $bits(I), $bits(data_t), d, x);
  end
endmodule

module ifacetype1;
  bus_if #(.T(logic [7:0]), .W(5)) b();
  child c(b);
endmodule
