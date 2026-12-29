set -xe

# Using a member of a null handle stops the simulation

cat > t.sv <<'END'
module t;
   class A; int x; function int g(); return x; endfunction virtual function int v(); return x; endfunction endclass
   class C; A a; endclass
   A a; C c = new; int i;
   initial begin
      if ($test$plusargs("m1")) i = a.x;
      if ($test$plusargs("m2")) a.x = 1;
      if ($test$plusargs("m3")) i = a.g();
      if ($test$plusargs("m4")) i = a.v();
      if ($test$plusargs("m5")) i = c.a.x;
      if ($test$plusargs("m6")) begin c = null; c.a = null; end
      $display("end %0d", i);
   end
endmodule
END

nvc -a t.sv -e t

nvc -r t +m0 | grep "end 0"

for i in 1 2 3 4 5 6; do
   nvc -r t +m$i > out 2>&1 && exit 1
   cat out
   grep "member of a null object handle used" out
   if grep "Caught\|^end" out; then exit 1; fi
done

# A variable of a module is a signal, for which there is no version of a
# virtual task

cat > t2.sv <<'END'
module t2;
   class A; virtual task f(ref int x); #1 x = 1; endtask endclass
   A a = new; int i;
   initial a.f(i);
endmodule
END

nvc -a t2.sv -e t2 -r > out 2>&1 && exit 1
cat out
grep "cannot be passed by reference to virtual task 'A::f'" out
