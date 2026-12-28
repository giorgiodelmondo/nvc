module dynarr2;
  int d[], x;
  initial begin
    x = d.size() + d.size;               // OK
    d.delete();                          // OK
    d.reverse();                         // OK
    x = d.sum();                         // OK
  end
endmodule
