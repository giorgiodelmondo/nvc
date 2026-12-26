// Initial values of local variables are part of the sensitivity list
module vsens3;
  logic [3:0]  a, b, w, y, z, q;
  logic [3:0]  en;
  int          c, errors = 0;

  always_comb begin
    automatic logic [3:0] t = a + 1;
    y = t;
  end

  always @* begin
    automatic logic [3:0] t = a + 1;
    z = t ^ b;
  end

  always_comb begin
    c = 0;
    for (int i = a, j = b; i < 16; i++)
      c += j;
  end

  function automatic logic [3:0] f(logic [3:0] x);
    logic [3:0] t = a;
    return t + x;
  endfunction

  always_comb q = f(b);

  always_comb begin
    w = 0;
    case (4'd5) inside
      [a : 4'd9], en: w = 1;
      default:        w = 2;
    endcase
  end

  function void check(int line, int got, int want);
    if (got !== want) begin
      $display("line %0d: a=%0d b=%0d: got %0d but expected %0d", line, a, b,
               got, want);
      errors++;
    end
  endfunction

  initial begin
    en = 0;
    for (int i = 0; i < 16; i++) begin
      a = i;
      for (int j = 0; j < 3; j++) begin
        b = i ^ j;
        en = i;
        #1;
        check(`__LINE__, y, (i + 1) % 16);
        check(`__LINE__, z, ((i + 1) % 16) ^ b);
        check(`__LINE__, c, (16 - i) * b);
        check(`__LINE__, q, (a + b) % 16);
        check(`__LINE__, w, i <= 5 ? 1 : 2);
      end
    end

    if (errors == 0)
      $display("PASSED");
    else
      $display("FAILED: %0d errors", errors);
  end
endmodule
