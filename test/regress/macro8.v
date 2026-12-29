// Macros with defaults, quotes and joined names
`define A 3
`define B(x,y=4) ((x)*(y))
`define S(x) `"x is `\`"q`\`" `"
`define CAT(a,b) a``b
`define ML(x) \
  x = x + 1; \
  x = x * 2;
`ifndef A
 module bad; endmodule
`elsif NOPE
 bad
`else
`ifdef A
module macro8; integer xy, i; initial begin xy=`B(`A+1); if (xy!=16)
   $display("FAILED 1"); `CAT(x,y)=`B(2,`B(1,3)); if (xy!=6)
   $display("FAILED 2"); i=1; `ML(i) if (i!=4) $display("FAILED 3");
`undef A
`ifdef A
 $display("FAILED 4");
`endif
 if (`S(a)!="a is \"q\" ") $display("FAILED 5 %s",`S(a)); $display("PASSED");
    end endmodule
`endif
`endif
`resetall
`default_nettype wire
