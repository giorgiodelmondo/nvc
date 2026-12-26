// Edges and other kinds of expressions in event controls
module evexpr2;
   typedef struct packed {logic v;
   logic [2:0] d;
   } s_t;
   s_t s=0;
   logic [3:0] p=0;
   int k=0;
   real r=0;
   logic clk=0;
   bit [7:0] m[4];
   logic [99:0] w=0;
   bit b1=0,b2=0;
   int n[12];
   function int f(int x);
      return x/2;
   endfunction

   always @(posedge p[k]) n[0]++;
   always @(negedge p[k]) n[1]++;
   always @(f(k)) n[2]++;
   always @(r > 1.0) n[3]++;
   always @(r * 0.0) n[4]++;
   always @(s.d[k]) n[5]++;
   always @(m[k][1:0]) n[6]++;
   always @(w[k +: 70]) n[7]++;
   always @(posedge clk, negedge (b1 | b2)) n[8]++;
   always @(k inside {[2:3]}) n[9]++;
   always @(^p) n[10]++;
   always @(clk ? p[0] : p[1]) n[11]++;
   task automatic t(int i);
      @(p[i] & p[0]);
      $display("t%0d %0t", i, $time);
   endtask

   task sh;
      #1 for (int i=0;i<12;i++) $write("%0d ",n[i]);
      $display("");
   endtask

   initial fork
      t(1);
      t(2);
      @(p[3] || p[2]) $display("or %0t",$time);
   join
   initial begin
      #1 for (int i=0;i<12;i++) n[i]=0;
      p[0]=1;
      sh;
      k=1;
      sh;
      p[1]=1;
      sh;
      k=2;
      sh;
      k=3;
      sh;
      r=1.5;
      sh;
      r=1.7;
      sh;
      r=0;
      sh;
      s.d[1]=1;
      sh;
      k=1;
      sh;
      m[0]=3;
      sh;
      m[1]=4;
      sh;
      m[1]=5;
      sh;
      w[99]=1;
      sh;
      w[60]=1;
      sh;
      clk=1;
      sh;
      b1=1;
      sh;
      b2=1;
      sh;
      b1=0;
      sh;
      b2=0;
      clk=0;
      sh;
      p=4'b1111;
      sh;
      p=4'b1110;
      clk=1;
      sh;
      p='x;
      sh;
      p='z;
      sh;
      p=0;
      sh;
      $display("PASSED");
      $finish;
   end
endmodule
