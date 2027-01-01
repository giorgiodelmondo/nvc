// Assignment patterns for nets, continuous assignments and default values of
// array ports
typedef struct packed { logic [3:0] hi, lo; } pair_t;

module sub(input [7:0] a [0:1] = '{8'd1, 8'd2}, output logic [7:0] y);
  assign y = a[0] + a[1];
endmodule

module patnet1;
  int errors = 0;
  `define CHECK(got, want) if ((got) !== (want)) begin errors++; \
    $display("FAILED line %0d: %b /= %b", `__LINE__, got, want); end

  wire [1:0][3:0][3:0] n;
  wire [1:0][1:0] m = '{'{1, 0}, '{0, 1}};
  wire pair_t p;
  logic [1:0][7:0] v;
  wire [7:0] y0, y1;
  logic [7:0] arr [0:1] = '{8'd5, 8'd6};

  assign n = '{'{1, 2, 3, 4}, '{5, 6, '{0, 1, 1, 1}, 8}};
  assign p = '{hi:4'h3, lo:4'h4};
  assign v = '{default:8'h11};

  sub u0(.y(y0));
  sub u1(arr, y1);

  initial begin
    #1;
    `CHECK(n, 32'h12345678)
    `CHECK(m, 4'b1001)
    `CHECK(p, 8'h34)
    `CHECK(v, 16'h1111)
    `CHECK(y0, 8'd3)
    `CHECK(y1, 8'd11)
    if (errors == 0) $display("PASSED");
  end
endmodule
