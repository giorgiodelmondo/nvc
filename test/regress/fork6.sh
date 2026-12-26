set -xe

# Uses of named events and forks which are not valid or not supported

cat >bad1.sv <<'END'
module bad1;
  event e, a[2];
  int n;
  function int f;
    fork #1; join
    f = 1;
  endfunction
  initial begin
    n = e;
    e = 1;
    -> n;
    -> a;
    @(posedge e);
    if (e) n = 1;
  end
  always_comb begin
    fork n = 1; join
  end
  final fork join_none
endmodule
END

if nvc -a bad1.sv >out1 2>&1; then
  exit 1
fi

cat out1
grep "a fork in a function must end with join_none" out1
grep "named event 'e' cannot be used in this context" out1
grep "the target of an event trigger must be a named event" out1
grep "an array of named events cannot be used as a whole here" out1
grep "a named event does not have edges" out1
grep "cannot contain timing controls" out1
grep "a final procedure cannot contain a fork" out1

cat >bad2.sv <<'END'
module sub (input event i);
  int n;
endmodule

module bad2;
  sub u ();
  initial -> u.n;
endmodule

module bad3;
  initial begin : b
    fork
      begin #1 disable b; end
    join_none
    #5;
  end
endmodule

module bad4;
  sub u (.i(1'b0));
endmodule
END

nvc -a bad2.sv

for i in 2 3 4; do
  if nvc -e --no-save bad$i -r >out$i 2>&1; then
    exit 1
  fi
  cat out$i
done

grep "'n' is not a named event" out2
grep "sorry, cannot disable 'b' from here" out3
grep "cannot be connected to port 'i' which has event type" out4

cat >bad5.sv <<'END'
module bad5;
  initial begin
    forever begin
      fork break; join
    end
  end
  task automatic t;
    fork return; join
  endtask
endmodule
END

if nvc -a bad5.sv >out5 2>&1; then
  exit 1
fi

cat out5
grep "break" out5
grep "return" out5
