// Initial values of static variables in a procedure which need a loop
module localinit1;
  typedef struct {
    bit [3:0] nibble[3] = '{default: 4'h9};
    real      r[2] = '{1.5, 2.5};
  } fixed_t;
  typedef struct {
    bit [64:0] wide[2] = '{65'h1_0000_0000_0001, 65'h5};
    int        map[string] = '{"a": 1, "b": 2};
  } dynamic_t;

  int count = 0;

  initial begin
    static int first = 3;
    fixed_t a;
    static int second = first + 1;
    fixed_t b[2];
    dynamic_t c;
    repeat (2) begin
      static int keep = 10;
      dynamic_t d;
      keep++;
      count = keep + d.map["b"];
    end
    if (first == 3 && second == 4 && a.nibble[2] == 9 && a.r[1] == 2.5
        && b[1].nibble[0] == 9 && b[1].r[0] == 1.5
        && c.wide[0] == 65'h1_0000_0000_0001 && c.wide[1] == 5
        && c.map["a"] == 1 && c.map.num() == 2 && count == 14)
      $display("PASSED");
    else
      $display("FAILED %0d %0d %0d", first, second, count);
  end
endmodule
