// Warnings for an index which is not valid or has no element
module assoc8;
  int         m[int], c;
  string      s[string];
  logic [3:0] u[*];
  int         q[int][$];
  logic [7:0] x;
  int         k;
  initial begin
    k = m[5];                     // Warning
    k = s["abc"].len();           // Warning
    k = u[80'h1234];              // Warning
    k = q[1].size();              // Warning
    m[x] = 1;                     // Warning
    k = m[x];                     // Warning
    k = m.exists(x);              // Warning
    m.delete(x);                  // Warning
    k = m.next(k);                // OK
    k = 0;
    m.delete(1);                  // OK
    q[1].delete();                // OK
    m[2]++;                       // OK
    m[3] += 4;                    // OK
    q[2].push_back(1);            // OK
    s["x"] = {s.exists("x") ? s["x"] : "", "y"};  // OK
    k = m.exists(9) && m[9] == 1; // OK
    m = '{default: 7};
    k = m[1];                     // OK
    m[2][0] = 0;                  // OK
    assert (m[2] == 6 && q.num() == 1 && s["x"] == "y");
    $display("PASSED");
  end
endmodule
