// Implicit event lists with elements selected by genvars and parameters
module sens1_sub #(parameter int K = 1, parameter int M = K + 1)
                  (input logic [7:0] a [4], output logic [7:0] y, z);
  // K and M select one element of the port
  always_comb y = a[K] + 1;
  always @* z = a[M][K+:4];
endmodule

module sens1;
  typedef struct packed { logic [3:0] hi; logic [3:0] lo; } s_t;

  localparam int N = 4;
  logic [N-1:0] en = 0;
  logic [7:0]   w [N], x [N], chain [N], sum [N];
  logic [31:0]  v, y, z, u;
  s_t           st [N];
  logic [3:0]   m [N];
  logic [7:0]   in [N];
  logic [7:0]   py, pz;
  logic [1:0]   sel = 0;
  int           runs [N];
  int           errors = 0;

  function automatic int next(input int i);
    return i + 1;
  endfunction

  for (genvar i = 0; i < N; i++) begin : g
    // Each process reads back what it writes
    always_comb begin
      w[i] = 0; y[8*i+:8] = 0;
      if (en[i]) begin w[i] = 8'h60 + i; y[8*i+:8] = w[i]; end
    end
    always_comb begin
      v[8*i+:8] = 0; z[8*i+:8] = 0;
      if (en[i]) begin v[8*i+:8] = 8'h61; z[8*i+:8] = v[8*i+:8]; end
    end
    always @(*) begin
      x[i] = 0; u[8*i+7-:8] = 0;
      if (en[i]) begin x[i] = 8'h70 + i; u[8*i+7-:8] = x[i]; end
    end
    always_comb begin
      st[i].hi = 0; m[i] = 0;
      if (en[i]) begin st[i].hi = 5; m[i] = st[i].hi; end
    end

    // There is no element -1 or N
    always_comb begin
      if (i == 0) chain[i] = in[i];
      else chain[i] = chain[i-1] + in[i];
    end
    always @* begin : b
      logic [7:0] tmp [N];              // Is not an event
      tmp[i] = in[i];
      sum[i] = tmp[i];
      if (i < N - 1) sum[i] = sum[i] + in[next(i)];
      if (i > 1) sum[i] = sum[i] + in[i-2][3:0];
    end

    // Only runs if its own element changes
    always @* begin
      runs[i] = runs[i] + (in[i] >= 0);
    end
  end

  logic [7:0] picked;
  always_comb picked = in[sel] ^ in[N-1];

  sens1_sub #(.K(2)) sub (in, py, pz);

  task check(input string name, input int got, want);
    if (got !== want) begin
      $display("FAILED at %0t: %s %h, expected %h", $time, name, got, want);
      errors++;
    end
  endtask

  int old [N];

  initial begin
    foreach (in[i]) in[i] = i + 1;
    foreach (runs[i]) runs[i] = 0;
    #1 en = 4'b1011;
    #1;
    check("y", y, 32'h63006160);
    check("z", z, 32'h61006161);
    check("u", u, 32'h73007170);
    check("m", {m[3], m[2], m[1], m[0]}, 16'h5055);
    check("chain", chain[3], 10);
    check("sum0", sum[0], 3);
    check("sum1", sum[1], 5);
    check("sum2", sum[2], 8);
    check("sum3", sum[3], 6);
    check("py", py, 4);
    check("pz", pz, 1);
    check("picked", picked, 5);

    foreach (runs[i]) old[i] = runs[i];
    in[1] = 8'h20;
    #1;
    check("chain1", chain[1], 8'h21);
    check("chain3", chain[3], 8'h28);
    check("sum0b", sum[0], 8'h21);
    check("sum1b", sum[1], 8'h23);
    check("sum3b", sum[3], 4);
    check("runs0", runs[0], old[0]);
    check("runs1", runs[1], old[1] + 1);
    check("runs2", runs[2], old[2]);
    sel = 1;
    #1 check("picked1", picked, 8'h24);
    in[1] = 8'h21;
    #1 check("picked2", picked, 8'h25);
    in[2] = 8'hf0; in[3] = 8'hf4;
    #1;
    check("py2", py, 8'hf1);
    check("pz2", pz, 8'hd);
    check("picked3", picked, 8'hd5);
    en = 0;
    #1 check("y0", y | z | u, 0);

    if (errors == 0) $display("PASSED");
  end
endmodule
