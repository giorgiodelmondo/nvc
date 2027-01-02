// The conditional operator with objects and virtual interfaces

interface bus; logic [7:0] d; endinterface
module class21; bus b1(), b2(); logic s; int err; class K; int v; function new(int x); v = x; endfunction endclass K a, b, q, qq[$]; virtual bus v;
 `define CHK(x) if (!(x)) begin err++; $display("bad %0d", `__LINE__); end
 function automatic K mk(int x); err++; return new(x); endfunction
 function automatic K sel(logic s, K x, K y); return s ? x : y; endfunction
initial begin a = new(1); b = new(2); qq.push_back(a); qq.push_back(b);
 foreach (qq[i]) begin s = i; q = s ? qq[1] : qq[0]; `CHK(q == qq[i]) q = (s ? qq[1] : s === 1 ? null : qq[0]); `CHK(q == qq[i]) end
 s = 1'bx; q = sel(s, a, b); `CHK(q == null) q = s ? a : a; `CHK(q == a) q = s ? a : null; `CHK(q == null) v = s ? b1 : b2; `CHK(v == null) v = s ? b1 : b1; `CHK(v == b1)
 `CHK(sel(1, a, b) == a) `CHK(sel(0, a, b) == b) `CHK((s ? a : b) == null)
 s = 0; q = s ? mk(3) : b; `CHK(err == 0) `CHK(q == b) q = s ? a : mk(7); `CHK(err == 1) err = 0; `CHK(q.v == 7)
 if (err == 0) $display("PASSED"); end endmodule
