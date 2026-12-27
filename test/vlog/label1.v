module label1;
  reg r;

  initial
    name1: fork  // OK
      r = 1;
    join: name1

  initial
    name2: fork : name2  // Error
      r = 1;
    join: name2

  initial
    name3: begin  // OK
      r = 1;
    end: name3

  initial
    name4: begin : name4  // Error
      r = 1;
    end: name4

endmodule // label1
