module trireg2;
  trireg a [2];         // Error
  trireg (medium) b;    // OK
  wire w;
  initial disable w;    // Error
  initial begin
    disable later;      // OK
    disable nobody;     // Error
  end
  initial begin : later
    disable later;      // OK
  end
endmodule
