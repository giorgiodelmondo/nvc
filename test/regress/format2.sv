// The case of the letter of a real conversion is that of the exponent
module format2;
  string s;
  initial begin
    $sformat(s, "%E|%0.2G|%g|%0F|%H", 1.5e10, 2.5e-8, 1e100, 0.5, 12'hab);
    $display("%s", s);
    $display("%12.3E|%-12.1G|", -1234.5, 1e-7);
    if (s == "1.500000E+10|2.5E-08|1e+100|0.500000|0ab")
      $display("PASSED");
    else
      $fatal(1, "wrong");
  end
endmodule
