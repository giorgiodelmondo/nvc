set -e

# Print statements, declarations and expressions of many kinds

cat >t.vhd <<'EOF'
package gp is
  generic (type t; n : integer := 3);
  function id (x : t) return t;
end package;

package body gp is
  function id (x : t) return t is begin return x; end function;
end package body;

package gi is new work.gp generic map (t => integer, n => 4);

package user is
  generic (package p is new work.gp generic map (<>));
end package;

package user2 is
  generic (package p is new work.gp generic map (t => bit, n => 5));
end package;

context ctx is
  library ieee;
  use ieee.std_logic_1164.all;
end context;

context work.ctx;

entity t is
  generic (g : integer := 1);
  port (i : in bit := '0'; o : out bit);
begin
  assert g > 0 report "bad" severity warning;
end entity;

architecture a of t is
  type node;
  type ptr is access node;
  type node is record
    val  : integer;
    link : ptr;
  end record;
  type un is array (natural range <>) of bit_vector;
  subtype sn is un(1 to 2)(3 downto 0);
  subtype so is un(open)(3 downto 0);
  type rs is record f : bit_vector; end record;
  subtype rc is rs(f(1 to 2));
  signal x : integer := 0;
  signal b : bit_vector(1 to 4);
  signal gs : std_logic bus;
  signal sl : std_logic;
  disconnect gs : std_logic after 1 ns;
  function to_bit (n : integer) return bit is begin return '1'; end;
  function to_int (n : bit) return integer is begin return 1; end;
  component comp is
    generic (w : integer);
    port (p : in integer; q : out bit);
  end component;
  signal bi : bit;
  procedure p (n : integer; variable r : out integer) is
    variable l : ptr := new node'(1, null);
    variable m : ptr := new node;
  begin
    while l /= null loop
      l := l.all.link;
      next when n = 1;
      exit when n = 2;
    end loop;
    outer: loop
      loop
        next outer when n > 5;
        exit outer;
      end loop;
    end loop;
    return when n = 3;
    deallocate(m);
    r := 1;
    null;
  end procedure;
begin
  postponed process is begin wait; end process;
  postponed assert x >= 0;
  c1 : case g generate
    when 1 => signal z : bit; begin z <= '1'; end;
    when alt: 2 | 3 =>
      x <= 1;
    when others =>
  end generate;
  i1 : if g = 1 generate
    signal y : bit;
  begin
    y <= '0';
  elsif g = 2 generate
  else generate
    assert false;
  end generate;
  u1 : component comp generic map (w => 1)
    port map (p => to_int(bi), to_int(q) => x);
  bg : block (x = 1) is
  begin
    gs <= guarded '1' after 1 ns;
    with x select gs <= guarded '1' when 1, '0' when others;
    gs <= guarded '0' when x = 1 else '1';
  end block;
  with x select b <= "0001" when 1 | 2, unaffected when others;
  process is
    variable v : integer;
    variable s : bit_vector(1 to 4);
  begin
    with x select v := 1 when 0, 2 when others;
    v := 3 when x = 1 else 4 when x = 2 else 5;
    x <= force 3;
    x <= release;
    b <= reject 1 ns inertial "1010" after 2 ns, "0000" after 3 ns;
    b <= transport "1010" after 2 ns;
    if x = 1 then null; elsif x = 2 then null; else null; end if;
    case x is when 1 | 2 => null; when 3 to 5 => null; when others => null; end case;
    case? s is when "1--1" => null; when others => null; end case?;
    s := (1 => '1', 2 to 3 => '0', others => '1');
    (s(1 to 2), s(3 to 4)) := bit_vector'("1100");
    wait on x until x = 1 for 1 ns;
    report "x" severity note;
  end process;
end architecture;

library nosuch;

configuration cf of t is
  for a
    for u1 : comp use open; end for;
    for all : comp end for;
  end for;
end configuration;
EOF
sed -e '/library nosuch/d' -e '/for all : comp end for/d' -e 's/when "1--1"/when "1001"/' t.vhd > t2.vhd
mv t2.vhd t.vhd

cat >v.sv <<'EOF'
interface bus #(parameter int W = 4) (input logic clk);
  logic [W-1:0] d;
  function automatic int f(int x); return x; endfunction
  task t(); endtask
  logic clk2;
  wire w;
  modport m(input d, output clk2, inout w, import f, import task t());
endinterface

package pk;
  import "DPI-C" context function int cf(input int a);
  import "DPI-C" pure function real pf(input real a);
  typedef struct packed { logic a; logic [2:0] b; } st;
  typedef union packed { st s; logic [3:0] v; } un;
  class base; int x; function new(int a); x = a; endfunction endclass
  class ext extends base;
    function new(int a); super.new(a + 1); endfunction
  endclass
endpackage

module sub(bus.m b, input uwire uw, inout tri t);
endmodule

module m(input a, b, c, output y);
  reg n1x;
  import pk::*;
  uwire u1; tri t1; wand w1; wor w2; tri0 t0; tri1 t2; supply0 s0; supply1 s1;
  pmos (y1, a, b); nmos (y1, a, b); rnmos (y2, a, b); rpmos (y2, a, b);
  cmos (y3, a, b, c); rcmos (y3, a, b, c); tran (t1, w1); rtran (t1, w1);
  tranif1 (t1, w1, a); rtranif0 (t1, w1, a); bufif0 #(1, 2, 3) (y4, a, b);
  notif1 #2 g1 (y5, a, b); and #(1, 2) g2 (y6, a, b, c);
  nand n1 (y7, a, b); nor n2 (y7, a, b); xnor n3 (y7, a, b);
  wire #(1, 2) dn = a ~^ b;
  assign (pull1, weak0) #(1:2:3) y = ~&{a, b} ~^ ~|{b, c};
  event e; int i; int q[$]; int as[string]; semaphore sm; real r; realtime rt;
  un x; string s; reg rg; int dd[]; int aa[*];
  bus #(8) u(a);
  always_latch if (a) rg <= b;
  always_comb i = a ? 1 : 2;
  always_ff @(posedge a iff b or negedge c) x.v <= 4'b1;
  initial begin
    ->> #1 e;
    -> e;
    #(1) i = 1;
    fork : fk
      automatic int k = 1;
      #1;
      begin : named i++; end
    join_any
    disable fk;
    fork join_none
    wait fork;
    disable fork;
    for (int j = 0, l = 1; j < 3; j++, l += 2) begin
      if (j == 1) continue;
      break;
    end
    do i--; while (i > 0);
    while (i < 0) i = i + 1;
    repeat (2) @(e);
    forever begin #1; break; end
    foreach (dd[n]) dd[n] = n;
    assign rg = 1; deassign rg; force rg = 0; release rg;
    x.s = '{a: 1, b: 2};
    x.s = '{default: 0};
    unique case (i) 1: ; 2, 3: ; default: ; endcase
    priority casez (x) 4'b1??0: ; endcase
    casex (x) 4'b1xx0: ; endcase
    case (i) inside [1:3]: ; endcase
    i = a inside {0, [2:4]} ? $clog2(8) : 3;
    s = {"a", "b"}; q = '{1, 2}; q.push_back(3);
    i <= repeat (2) @(posedge a) 3;
    i = #2 4;
    wait (a == 1) i = 5;
    r = cf(1) + pf(2.0);
    {<<8 {x}} = 4'b1010;
    void'(cf(2));
    assert (i > 0) else $error("no");
    i = 4'sd3 ** 2 >>> 1 % 3;
    i = (a && b) || !c && (a === b) || (a !== b) || (a ==? 1'b?) || (a !=? 1);
  end
  task automatic tk(input int a1, output int b1, inout int c1, ref int d1,
                    const ref int e1); b1 = a1; endtask
  function void fv(); endfunction
  final $display("end");
  genvar gv;
  generate
    for (gv = 0; gv < 2; gv = gv + 1) begin : gl wire z; end
    if (1) begin : gi wire z; end else begin : ge wire z; end
    case (1) 1: wire cz; default: wire cy; endcase
  endgenerate
  specify
    specparam tp = 1;
    (a => y) = (1, 2);
    (posedge a *> (y +: b)) = 3;
    if (b) (a => y) = 4;
    ifnone (a => y) = 5;
    $setup(a, posedge b, 1, n1x);
    $hold(posedge b, a, 1);
    $setuphold(posedge b, a, 1, 2);
    $recovery(posedge b, a, 1);
    $removal(posedge b, a, 1);
    $recrem(posedge b, a, 1, 2);
    $period(posedge b, 5);
    $width(posedge b, 5, 1);
    $skew(posedge b, a, 1);
  endspecify
endmodule

primitive pr(q, c, d); output q; reg q; input c, d; initial q = 0;
  table (01) 0 : ? : 0; r 1 : ? : 1; f ? : ? : -; ? * : ? : -; endtable
endprimitive
EOF

cat >p.vhd <<'EOF'
entity p is end entity;
architecture a of p is
  signal clk, a, b, c, d : bit;
  signal n : integer;
begin
  -- psl default clock is rising_edge(clk);
  -- psl p1 : assume always (a -> next b);
  -- psl p2 : restrict {a[*]; b};
  -- psl p3 : restrict_guarantee {a; b};
  -- psl p4 : assume_guarantee always a;
  -- psl p7 : assert always (a -> next (prev(b) = b));
  -- psl p8 : assert always (rose(a) -> stable(b)) sync_abort c;
  -- psl p9 : assert always (fell(a) -> next! b) async_abort c;
  -- psl p10 : assert a before b;
  -- psl p11 : assert a before_ b;
  -- psl p12 : assert a before! b;
  -- psl p13 : assert a before!_ b;
  -- psl p14 : assert a until_ b;
  -- psl p15 : assert a until!_ b;
  -- psl p16 : assert always {a; b[*2]; c[+]; d[=1 to 2]; a[->1]} |-> {b : c};
  -- psl p20 : cover {a; b} report "seen";
  -- psl p21 : assert always (nondet({1, 2}) = 1);
  -- psl p22 : assert always (a union b) = '1';
  -- psl p23 : assert always next_a[1 to 3] (b);
  -- psl p24 : assert always next_e[1 to 3] (b);
  -- psl p25 : assert always next_event(a)(b);
  -- psl p26 : assert always next_event(a)[2](b);
  -- psl p27 : assert eventually! a;
end architecture;
EOF

nvc --std=2019 -a t.vhd
nvc --std=2008 --work=w1 -a --psl p.vhd
nvc --std=2008 -a v.sv

for u in GP GI USER USER2 CTX T T-A CF; do
  echo "== $u"
  nvc --std=2019 --dump $u
done >out.txt 2>&1

echo "== PSL" >>out.txt
nvc --std=2008 --work=w1 --dump P-A >>out.txt 2>&1

echo "== GP body" >>out.txt
nvc --std=2019 --dump -b GP >>out.txt 2>&1

for u in BUS PK SUB M PR; do
  echo "== $u"
  nvc --std=2008 --dump $u
done >>out.txt 2>&1

# After the elaboration
nvc --std=2008 --work=w2 -a v.sv -e m
echo "== elaborated" >>out.txt
nvc --std=2008 --work=w2 --dump -E m >>out.txt 2>&1

diff -u $TESTDIR/regress/gold/dump6.txt out.txt
