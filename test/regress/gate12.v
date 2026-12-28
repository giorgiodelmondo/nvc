// MOS switches: see 1800-2023 sections 28.7 to 28.9
module gate12;
  supply0 gnd;
  supply1 vdd;
  reg a, b, d, c;
  reg [3:0] bus, en;
  wire nand_o, inv_n, inv_o, n1, n2;

  // CMOS nand
  pmos p1(nand_o, vdd, a);
  pmos p2(nand_o, vdd, b);
  nmos (nand_o, n1, a), (n1, gnd, b);

  // Inverter with a resistive load
  pullup (inv_o);
  nmos m1(inv_o, gnd, a);

  // Pass gates
  wire yn, yp, yc, yr, yd;
  nmos (yn, d, c);
  pmos (yp, d, c);
  cmos t1(yc, d, c, ~c);

  // The output of a resistive switch is weaker than a normal driver
  wire src = d;
  rnmos (yr, src, 1'b1);
  assign yr = c ? 1'bz : 1'b1;
  rnmos (yd, src, 1'b1);
  assign (pull1, pull0) yd = 1'b1;

  // Arrays and delays
  wire [3:0] arr, arrn;
  wire [3:0] busn = ~bus;
  nmos s[3:0](arr, bus, en);
  pmos sn[3:0](arrn, busn, c);
  wire late;
  nmos #(3, 4, 5) (late, d, c);

  integer i;
  initial begin
    for (i = 0; i < 4; i = i + 1) begin
      {a, b} = i;
      #1 $display("a=%b b=%b nand=%b inv=%b", a, b, nand_o, inv_o);
    end
    for (i = 0; i < 16; i = i + 1) begin
      case (i[1:0]) 0: d = 0; 1: d = 1; 2: d = 1'bx; 3: d = 1'bz; endcase
      case (i[3:2]) 0: c = 0; 1: c = 1; 2: c = 1'bx; 3: c = 1'bz; endcase
      #1 $display("d=%b c=%b n=%b p=%b cmos=%b r=%b rd=%b", d, c, yn, yp, yc, yr, yd);
    end
    bus = 4'b01xz; en = 4'b1101; c = 0;
    #1 $display("%b %b", arr, arrn);
    en = 4'b111x;
    #1 $display("%b", arr);
    d = 0; c = 0; #10;
    c = 1; d = 1; #2 $display("%b", late); #2 $display("%b", late);
    d = 0; #3 $display("%b", late); #2 $display("%b", late);
    c = 0; #4 $display("%b", late); #2 $display("%b", late);
  end
endmodule
