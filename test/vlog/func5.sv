module func5;
  typedef int arr_t [4];
  function int f1(int x [4]);   // Error
    return 0;
  endfunction
  task t1(input arr_t x);       // Error
  endtask
  task t2;
    input arr_t x;              // Error
    output [7:0] y [0:3];       // Error
  endtask
endmodule
