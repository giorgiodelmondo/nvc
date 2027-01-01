set -e

# The first message for each of these wrong pieces of VHDL, one per line:
#   D  declaration in an architecture
#   S  statement in a process
#   C  concurrent statement
#   E  whole file

cat > head.txt <<'EOF'
entity e is end entity;
architecture a of e is
EOF

cat > s.txt <<'EOF'
  signal s, i : bit;
begin
  process is
    variable v : integer;
    constant k : integer := 1;
    variable bv, bw : bit_vector(1 to 2);
    variable o : string(1 to 2);
    variable l : std.textio.line;
    procedure pr (x : integer) is begin end;
    procedure prs (signal x : bit) is begin end;
    procedure pro (x : out integer) is begin end;
    function fn (x : integer) return integer is begin return x; end;
  begin
EOF

cat > c.txt <<'EOF'
  signal s : bit;
  constant k : bit := '0';
  signal v : integer;
  component cc is
    port (a : inout bit; b : in bit := '0');
  end component;
begin
EOF

# A process for each piece takes long so there are several jobs
job () {
mkdir $1
while IFS= read -r line; do
    text=${line#? }
    case $line in
        D*) { cat head.txt; printf '%s\n' "$text"
              echo 'begin end architecture;'; } ;;
        S*) { cat head.txt s.txt; printf '%s\n' "$text"
              echo 'wait; end process; end architecture;'; } ;;
        C*) { cat head.txt c.txt; printf '%s\n' "$text"
              echo 'end architecture;'; } ;;
        E*) printf '%s\n' "$text" ;;
    esac > $1/bad.vhd
    rc=0
    (cd $1 && nvc --std=2008 --messages=compact -a bad.vhd 2> err.txt) || rc=$?
    printf '%s\n  %s ' "$line" $rc
    sed -n -E -e 's/^bad.vhd:[0-9:]* //' -e '/^(error|warning):/{p;q;}' \
        $1/err.txt | tr -d '\r' | cut -c1-110 | grep . || echo
done < $1.txt > $1.out
}

cat > cases.txt <<'EOF'
D constant c : bit_vector := 8y"00";
D constant c : bit_vector := q"00";
D type t is range 1 to integer'record;
D constant c : integer := work'high;
D signal s : bit; subtype t is integer range s'range'record;
D subtype t is nosuch;
D subtype t is integer range 1 to 2.0;
D subtype t is integer range true;
D subtype t is integer range "a" to "b";
D type t is range 1.0 to 2;
D type t is range 1 to 2.0;
D type t is range 1 to 'a';
D type t is range 'a' to 1;
D type t is range 1 to 5 units u; v = 2 w; end units;
D type t is range 1 to 5 units u; u = 2 u; end units;
D type t is (a, b, a);
D type t is ();
D type t is array (integer range <>, 1 to 2) of bit;
D type t is array (real) of bit;
D type t is array (1 to 2) of bit_vector;
D type t is record a : t; end record;
D type t is record a : bit; a : bit; end record;
D type t is record a : bit; end record t2;
D type t is record a : file_open_kind end record;
D type t is access bit; signal s : t;
D type t is file of bit; variable v : t;
D type t; constant c : t := 1;
D type t; signal s : t;
D type t is file of t2;
D file f : integer;
D file f : std.textio.text open 1 is "x";
D file f : std.textio.text is 1;
D signal s : bit := 1;
D signal s : bit := '0' after 1 ns;
D signal s : bit bus;
D signal s : bit register;
D signal s : bit_vector;
D signal s : integer range 5 to 1.0;
D constant c : bit;
D constant c : integer := "abc";
D variable v : bit;
D shared variable v : bit;
D shared variable v : nosuch;
D alias a : integer is nosuch;
D signal s : bit; alias a [return bit] : bit is s;
D signal s : bit; alias a : integer is s;
D signal s : bit; alias a [bit] is s;
D alias a is 5;
D alias a is work.nosuch.x;
D attribute a : nosuch;
D attribute a : integer; attribute a of nosuch : signal is 1;
D attribute a : integer; signal s : bit; attribute a of s : constant is 1;
D attribute a : integer; signal s : bit; attribute a of s : signal is "x";
D signal s : bit; attribute s of s : signal is 1;
D attribute foo of all : signal is 1;
D component c port (a : in bit) end component;
D component c port (a, a : in bit); end component;
D component c is end component d;
D component c port (a : in bit := 1); end component;
D for u : nosuch use entity work.nosuch;
D for all : nosuch use open;
D group g : t (a);
D signal s : bit; group g : s (s);
D group t is (signal, nosuch);
D disconnect s : bit after 1 ns;
D signal s : bit; disconnect s : bit after 1 ns;
D function f return bit is begin return 1; end function;
D function f return bit is begin return; end function;
D function f return bit is begin wait; return '0'; end function;
D function f return bit is begin return '0'; end function g;
D function f (x : out bit) return bit is begin return '0'; end function;
D function f (variable x : bit) return bit is begin return '0'; end function;
D function f (x : bit; x : bit) return bit is begin return x; end function;
D function f (x : bit) return nosuch is begin return x; end function;
D function "foo" (x : bit) return bit is begin return x; end function;
D function "and" (x, y, z : bit) return bit is begin return x; end function;
D function "not" (x, y : bit) return bit is begin return x; end function;
D function "+" return bit is begin return '0'; end function;
D procedure "and" (x : bit) is begin end procedure;
D procedure p (x : bit) is begin return 1; end procedure;
D procedure p (signal x : bit := '0') is begin end procedure;
D procedure p (file x : bit) is begin end procedure;
D procedure p (constant x : out bit) is begin end procedure;
D procedure p (x : inout std.textio.text) is begin end procedure;
D procedure p is begin p2; end procedure;
D pure function f return integer is begin report "x"; return now; end;
D shared variable v : integer; pure function f return integer is begin return v; end;
D function f return integer; constant c : integer := f; function f return integer is begin return 1; end;
D function f return integer;
D procedure p;
D type p is protected procedure q; end protected;
D type p is protected procedure q; end protected; type p is protected body end protected body;
D type p is protected body end protected body;
D type p is protected end protected q;
D package q is new nosuch;
D package q is new work.nosuch generic map (1);
D package q is end package; package body r is end package body;
D package q is generic (n : integer); end package;
D package q is generic (n : integer); end package; package r is new q;
D package q is generic (n : integer); end package; package r is new q generic map (m => 1);
D package q is generic (n : integer); end package; package r is new q generic map ("x");
D package q is generic (type t); end package; package r is new q generic map (5);
D package q is generic (function f return bit); end package; package r is new q generic map (5);
D package q is generic (function f return bit); end package; package r is new q generic map (nosuch);
D package q is generic (n : integer); end package; package r is new q generic map (1, 2);
D package q is generic (n : integer); end package; package r is new q generic map (n => 1, n => 2);
D use nosuch.all;
D use work.nosuch.all;
D use std.nosuch;
D use std.textio.nosuch;
D use 5;
D library nosuch_lib;
D constant c : integer := <<signal .a.b : integer>>;
D constant c : integer := <<nosuch a : integer>>;
D constant c : integer := (1 + );
D constant c : integer := 1 + "a";
D constant c : integer := abs true;
D constant c : integer := 1 ** 2.0;
D constant c : boolean := 1 and 2;
D constant c : boolean := 1 nand 2 nand 3;
D constant c : boolean := 1 < true;
D constant c : bit_vector(1 to 3) := "10";
D constant c : bit_vector(1 to 3) := (1 => '0');
D constant c : bit_vector(1 to 3) := ('0', 1 => '1', others => '0');
D constant c : bit_vector(1 to 3) := (others => '0', others => '1');
D constant c : bit_vector(1 to 3) := (others => '0', 1 => '1');
D constant c : bit_vector(1 to 3) := (1 => '0', 1 => '1', 2 => '0');
D constant c : bit_vector(1 to 3) := (5 => '0', others => '1');
D constant c : bit_vector := (others => '0');
D type r is record a, b : integer; end record; constant c : r := (1, 2, 3);
D type r is record a, b : integer; end record; constant c : r := (a => 1);
D type r is record a, b : integer; end record; constant c : r := (a => 1, z => 2);
D type r is record a, b : integer; end record; constant c : r := (a => 1, a => 2, b => 3);
D type r is record a, b : integer; end record; constant c : r := (1, a => 2);
D type r is record a, b : integer; end record; constant c : r := (a to b => 2);
D type r is record a : integer; end record; constant c : r := (a => 1); constant d : integer := c.z;
D type r is record a : bit_vector; end record; signal s : r;
D type r is record a : bit_vector; end record; signal s : r(z(1 to 2));
D type r is record a : bit; end record; signal s : r(a(1 to 2));
D constant c : integer := integer'nosuch(1);
D constant c : integer := integer'pos;
D constant c : integer := integer'pos(1, 2);
D constant c : integer := integer'pos(true);
D constant c : integer := bit_vector'length;
D constant v : bit_vector(1 to 2) := "10"; constant c : integer := v'length(2);
D constant v : bit_vector(1 to 2) := "10"; constant c : integer := v'length(true);
D constant v : integer := 1; constant c : integer := v'event;
D constant c : integer := integer'left(1);
D constant c : string := integer'image;
D constant c : string := integer'image(2.0);
D constant c : integer := integer'value(5);
D type r is record a : bit; end record; constant c : integer := r'left;
D signal s : bit; constant c : bit := s'delayed;
D signal s : bit; signal t : bit := s'driving_value;
D signal s : bit; constant c : integer := s(1);
D signal s : bit_vector(1 to 2); constant c : bit := s(1, 2);
D signal s : bit_vector(1 to 2); constant c : bit := s(true);
D signal s : bit_vector(1 to 2); constant c : bit := s(5);
D signal s : bit_vector(1 to 2); constant c : bit_vector := s(1 to 5);
D signal s : bit_vector(1 to 2); constant c : bit_vector := s(2 downto 1);
D constant c : integer := character(1);
D constant c : bit_vector := bit_vector(5);
D constant c : integer := integer'(true);
D constant c : integer := new integer;
D type a is access integer; constant c : a := new nosuch;
D constant c : integer := 1.all;
D constant c : time := 5 foo;
D constant c : integer := 16#xyz#;
D constant c : integer := 99999999999999999999;
D constant c : integer := 1 mod 0;
D constant c : integer := 2147483648;
D subtype s is nosuch_func bit;
D function rs (x : bit) return bit is begin return x; end; subtype s is rs bit;
D view v of nosuch is a : in; end view;
D constant c : integer := (1, 2);
D constant c : integer := ?? '1';
D constant c : boolean := bit'subtype'left;
S if 1 then null; end if;
S if true then null; end if foo;
S case 1 is when 1 => null; end case;
S case true is when true => null; when true => null; when others => null; end case;
S case true is when others => null; when false => null; end case;
S case 1 is when "a" => null; when others => null; end case;
S case 1.0 is when 1.0 => null; when others => null; end case;
S case bit_vector'("10") is when "1" => null; when others => null; end case;
S case 1 is when 1 to 5 => null; when 3 => null; when others => null; end case;
S case 1 is when 1 to 2.0 => null; when others => null; end case;
S case? 1 is when 1 => null; when others => null; end case;
S while 1 loop end loop;
S for i in 1 to 2.0 loop end loop;
S for i in nosuch loop end loop;
S for i in 1 to 2 loop i := 1; end loop;
S for i in bit_vector loop end loop;
S exit;
S next;
S l: loop exit m; end loop;
S l: if true then exit l; end if;
S loop next foo when true; end loop;
S loop exit when 1; end loop;
S loop end loop foo;
S wait for 5;
S wait until 1;
S wait on 5;
S wait on nosuch;
S assert 1;
S assert true report 5;
S assert true severity 5;
S report 5;
S report "x" severity "y";
S return 1;
S nosuch;
S nosuch(1);
S v := true;
S v := '1' after 1 ns;
S nosuch := 1;
S 5 := 1;
S k := 1;
S s := '1';
S v <= 1;
S s <= 1;
S s <= '1' after 1;
S s <= '1' after 2 ns, '0' after 1 ns;
S s <= reject 1 inertial '1';
S s <= reject 5 ns inertial '1' after 1 ns;
S s <= guarded '1';
S s <= null;
S (s, s) <= bit_vector'("10");
S (v, k) := bv;
S (v, 5) := bv;
S i <= '1';
S s <= force 1;
S s <= release '1';
S k <= force '1';
S v <= release;
S o := bv;
S bv := o;
S bv(1 to 5) := "10101";
S bv(true) := '1';
S write(l, "x");
S std.textio.write(5, 6);
S deallocate(v);
S file_close(v);
S s'delayed := '1';
S s'stable <= true;
S null
S begin null; end;
S if true then null; else null; else null; end if;
S pr(1);
S pr(x => 1, x => 2);
S pr(z => 1);
S pr(1, 2, 3);
S pr;
S prs(v);
S pro(1);
S pro(k);
S fn(1);
C nosuch;
C u : nosuch;
C u : entity work.nosuch;
C u : entity nosuch.nosuch;
C u : component nosuch;
C u : configuration work.nosuch;
C u : entity work.e(nosuch);
C u : entity work.e port map (1);
C u : entity work.e generic map (1);
C entity work.e;
C u : cc port map (s, s, s);
C u : cc port map (a => s, a => s);
C u : cc port map (z => s);
C u : cc port map (a => 5);
C u : cc port map (a => open);
C u : cc port map (b => '1', a => s);
C u : cc port map (b => k, a => s);
C u : cc generic map (n => 1) port map (s, s);
C u : cc port map (a => s'nosuch, b => s);
C g : if true generate end generate h;
C g : if 1 generate end generate;
C g : if s generate end generate;
C g : for i in 1 to 2.0 generate end generate;
C g : for i in 1 to v generate end generate;
C g : case 1 generate when 1 => end generate;
C g : case 1 generate when 1 => when 1 => when others => end generate;
C if true generate end generate;
C case 1 generate when others => end generate;
C b : block (1) is begin end block;
C b : block is begin end block c;
C b : block is port (a : in bit); port map (5); begin end block;
C s <= '1' when 1 else '0';
C with s select s <= '1' when 1, '0' when others;
C with s select s <= '1' when '1';
C with nosuch select s <= '1' when '1';
C s <= guarded '1';
C assert 1;
C 5;
C s(1);
C postponed nosuch;
C process (nosuch) begin end process;
C process (k) begin end process;
C process (s) begin wait; end process;
C process (all) begin wait; end process;
C process begin null; end process foo;
C p : process begin wait; end process q;
C process signal x : bit; begin wait; end process;
C process begin wait; end postponed process;
C l1 : s <= '1'; l1 : s <= '0';
E entity e is end entity f;
E entity e is port (a : in bit) end entity;
E entity e is port (a : nosuch bit); end entity;
E entity e is port (a : in bit; a : in bit); end entity;
E entity e is port (a : in std.textio.text); end entity;
E entity e is generic (a : out integer); end entity;
E entity e is generic (type t is nosuch); end entity;
E entity e is generic (package p is new nosuch generic map (<>)); end entity;
E entity e is generic (function f return bit is nosuch); end entity;
E entity e is port (); end entity;
E entity e is begin s <= '1'; end entity;
E entity e is end; architecture a of nosuch is begin end;
E architecture a of nosuch is begin end architecture;
E entity e is end; architecture a of e is begin end architecture b;
E package p is end package q;
E package body nosuch is end package body;
E entity e is end; package body e is end package body;
E package p is constant c : integer; end; package body p is end;
E package p is signal s : bit; end; package body p is signal t : bit; end;
E package p is function f return bit; end; package body p is end;
E configuration c of nosuch is for a end for; end;
E entity e is end; configuration c of e is for nosuch end for; end;
E entity e is end; architecture a of e is begin end; configuration c of e is for a for nosuch end for; end for; end;
E entity e is end; architecture a of e is begin end; configuration c of e is for a for u : cc end for; end for; end;
E entity e is end; architecture a of e is begin end; configuration c of e is for a end for; end configuration d;
E entity e is end; architecture a of e is signal s : bit; begin end; configuration c of e is for a for u : s end for; end for; end;
E context c is library ieee; use ieee.nosuch.all; end context;
E context c is end context d;
E context nosuch; entity e is end;
E context work.nosuch; entity e is end;
E entity x is end; context work.x; entity e is end;
E library 5;
E use work;
E foo
E entity
E entity e
E entity e is end; entity e is end; ;
E entity 5e is end;
E entity e is port (a : in bit); end; architecture a of e is begin a <= '1'; end;
E entity e is port (a : out bit); end; architecture x of e is signal s : bit; begin s <= a; process begin a := '1'; wait; end process; end;
E entity e is generic (n : integer); end; architecture x of e is begin process begin n := 1; wait; end process; end;
E package p is generic (n : integer); end; use work.p.all; entity e is end;
E package p is type t is protected end protected; end; package body p is end;
E entity e is end; architecture a of e is begin `foo end;
E /* unterminated
E entity e is end; architecture a of e is constant s : string := "abc
E entity e is end; architecture a of e is constant s : character := '
E entity \e is end;
E `if TOOL_TYPE = "x" then
E `error "hello"
E `else
E `if nosuch = "x" then `end if
E `protect foo
D type t is range 0 to 9; constant v : string := "ab"; constant c : integer := v'high(0);
D type t is array (1 to 2, 1 to 3) of bit; constant c : integer := t'length(3);
D type t is array (1 to 2, 1 to 3) of bit; signal s : t; constant c : integer := s'left(1 + 2);
D signal s : bit_vector(1 to 2); constant c : integer := s'length(0);
E package p is /* comment
E entity e is end; architecture a of e is begin assert false report integer'image(5 end;
E entity e is port (p : bit); end; architecture a of e is component c port (p : bit); end component; for u : c use entity work.e port map (nosuch); begin u : c port map (p); end;
E entity e is port (p : bit); end; architecture a of e is component c port (p : bit); end component; for u : c use entity work.e port map (p, p); begin u : c port map (p); end;
E entity e is port (p : bit); end; architecture a of e is component c port (p : bit); end component; for u, u : c use entity work.e; begin u : c port map (p); end;
E entity e is port (p : bit); end; architecture a of e is component c port (p : bit); end component; for x : c use entity work.e; begin u : c port map (p); end;
E entity e is port (p : bit); end; architecture a of e is component c port (p : bit); end component; for u : c use entity work.nosuch; begin u : c port map (p); end;
E entity e is port (p : bit); end; architecture a of e is component c port (p : bit); end component; for all : c use entity work.e; for all : c use entity work.e; begin u : c port map (p); end;
E entity e is end; architecture a of e is begin b : block is begin end block; end; configuration c of e is for a for nosuch(1) end for; end for; end;
E entity e is end; architecture a of e is begin g : for i in 1 to 2 generate end generate; end; configuration c of e is for a for g(1 to 5) end for; end for; end;
E entity e is end; architecture a of e is begin g : for i in 1 to 2 generate end generate; end; configuration c of e is for a for g(true) end for; end for; end;
EOF

for i in 0 1 2 3 4 5; do
    awk -v i=$i 'NR > i * 63 && NR <= (i + 1) * 63' cases.txt > job$i.txt
    job job$i &
done
wait
cat job0.out job1.out job2.out job3.out job4.out job5.out > out.txt

diff -u $TESTDIR/regress/gold/syntax5.txt out.txt
