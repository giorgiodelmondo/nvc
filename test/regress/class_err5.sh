set -xe

# A forward declaration hides the class with the same name outside
cat >a.sv <<'END'
class base;
  int value = 13;
endclass

module a;
  typedef class base;
  class derived extends base;
  endclass
  class base;
    int value = 42;
  endclass
endmodule
END

! nvc -a a.sv 2>out.txt
grep "class 'base' must be declared before it can be extended" out.txt
