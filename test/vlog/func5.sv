module func5;
  typedef int arr_t [4];
  function int f1(int x []);    // Error
    return 0;
  endfunction
  task t1(input arr_t x);       // OK
  endtask
  task t2;
    input string x [4];         // Error
    output [7:0] y [0:3];       // OK
  endtask
endmodule
