module noval1;
  int m[2];
  mailbox #(int) mb = new;
  initial begin : blk
    m[0] = blk + 1;                // Error
    mb.put.put(1);                 // Error
  end
endmodule
