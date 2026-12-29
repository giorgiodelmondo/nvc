// User defined primitives with edges and unknown inputs
primitive latch(q,c,d); output q; reg q; input c,d; initial q=1'b0; table 1
   0:?:0; 1 1:?:1; 0 ?:?:-; x 0:0:-; endtable endprimitive
primitive mux(o,s,a,b); output o; input s,a,b; table 0 1 ?:1; 0 0 ?:0; 1 ?
   1:1; 1 ? 0:0; x 1 1:1; x 0 0:0; endtable endprimitive
primitive dff(q,c,d); output reg q; input c,d; table (01) 0:?:0; r 1:?:1; f
   ?:?:-; ? *:?:-; (x1) 0:0:0; (0x) ?:?:-; endtable endprimitive
module udp6; reg c,d,s; wire q,o,f; latch l(q,c,d); mux #(1) m(o,s,c,d);
   dff(f,c,d);
initial begin c=0;d=1;s=0; #1 if (q!==0) $display("FAILED 1"); #1 c=1; #1 if
   (q!==1||f!==1) $display("FAILED 2 %b%b",q,f); d=0;#1 if(q!==0||f!==1)
   $display("FAILED 3"); if (o!==1) $display("FAILED 4"); s=1'bx; #2 if
   (o!==1'bx) $display("FAILED 5"); d=1; #2 if (o!==1) $display("FAILED 6");
   $display("PASSED"); end endmodule
