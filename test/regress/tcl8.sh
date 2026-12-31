set -e

# Every relation and property of VHPI for objects of different classes, asked
# with the commands of the Tcl shell, and the messages for wrong uses

cat >t.vhd <<'EOF'
package p is
  type rec is record
    x : integer;
    y : bit_vector(1 to 3);
  end record;
  type phys is range 0 to 1000 units u; ku = 10 u; end units;
  type ptr is access integer;
  type prot is protected procedure q; end protected;
  type mat is array (natural range <>, natural range <>) of bit;
  subtype small is integer range 1 to 5;
  constant c : integer := 4;
  procedure proc (n : in integer; signal s : out bit);
end package;

package body p is
  type prot is protected body procedure q is begin end; end protected body;
  procedure proc (n : in integer; signal s : out bit) is begin s <= '1'; end;
end package body;

use work.p.all;

entity sub is
  generic (g : integer := 2);
  port (i : in bit; o : out bit_vector(1 to g));
end entity;

architecture a of sub is
begin
  o <= (others => i);
end architecture;

use work.p.all;

entity t is
end entity;

architecture a of t is
  signal s1 : bit := '0';
  signal v : bit_vector(1 to 2);
  signal r : rec;
  signal m : mat(1 to 2, 1 to 2);
  signal e : real := 1.5;
  signal ph : phys := 3 u;
  signal ti : time := 5 ns;
  signal sm : small := 2;
  signal ch : character := 'x';
  signal st : string(1 to 20) := "a string of 20 chars";
  alias al : bit is v(1);
  shared variable sv : prot;
  constant k : integer := 9;
  signal i64 : integer_vector(1 to 2) := (7, 8);
begin
  u : entity work.sub generic map (2) port map (s1, v);
  g : for i in 1 to 2 generate
    signal z : bit;
  begin
    z <= s1 after 1 ns;
  end generate;
  h : if true generate
    b : block is begin end block;
  end generate;
  pr : process is
    variable va : integer := 1;
  begin
    s1 <= not s1 after 2 ns;
    wait on s1;
  end process;
end architecture;
EOF

cat >early.tcl <<'EOF'
puts [catch {vhpi::handle RootInst 0} e]; puts $e
puts [catch {vhpi::handle_by_name x 0} e]; puts $e
EOF

cat >t.tcl <<'EOF'
# Every relation and property for objects of different classes

set root [vhpi::handle RootInst 0]
set tool [vhpi::handle 1371 0]

proc try {what args} {
  if {[catch {uplevel #0 $args} result]} {
    puts "$what: error"
    return {}
  }
  return $result
}

proc show {what h} {
  if {$h eq "" || [vhpi::compare_handles $h [vhpi::null]]} { return }
  if {[catch {vhpi::get_str KindStr $h} kind]} { set kind ? }
  if {[catch {vhpi::get_str Name $h} name]} { set name ? }
  puts "$what: $kind $name"
}

set objects [list null [vhpi::null] root $root]
foreach n {s1 v r m e ph ti sm ch st al k i64 v(1) r.x u u.i g(1) g(1).z h.b pr} {
  if {[catch {vhpi::handle_by_name $n $root} h] || $h eq ""} {
    puts "no $n"
  } else {
    lappend objects $n $h
  }
}
foreach n {s1 r m ph} {
  lappend objects type($n) [vhpi::handle Type [vhpi::handle_by_name $n $root]]
}

foreach {n h} $objects {
  puts "== $n"
  for {set i 1301} {$i <= 1391} {incr i} {
    catch {show "$i" [vhpi::handle $i $h]}
  }
  for {set i 1501} {$i <= 1569} {incr i} {
    catch {foreach r [vhpi::iterate $i $h] { show "$i" $r }}
    catch {show "$i\[0\]" [vhpi::handle_by_index $i $h 0]}
  }
  for {set i 1001} {$i <= 1130} {incr i} {
    if {![catch {vhpi::get $i $h} r] && $r ne ""} { puts "$i = $r" }
  }
  for {set i 1301} {$i <= 1325} {incr i} {
    if {![catch {vhpi::get_str $i $h} r] && $r ne ""} { puts "$i = $r" }
  }
  if {![catch {vhpi::get_value $h} r]} { puts "value $r" }
}

# Wrong uses

puts "== errors"
proc bad {args} {
  if {[catch {uplevel #0 $args} result]} {
    puts "$args: $result"
  } else {
    puts "$args: no error: $result"
  }
}
set s1 [vhpi::handle_by_name s1 $root]
foreach c {null handle handle_by_name handle_by_index iterate get get_str
           get_value put_value assert compare_handles} {
  bad vhpi::$c 1 2 3 4 5 6
}
bad vhpi::handle nosuch $s1
bad vhpi::handle Type nosuch
bad vhpi::handle 1392 $s1
bad vhpi::handle 12x $s1
bad vhpi::handle_by_name s1 nosuch
bad vhpi::handle_by_name nosuch 0
bad vhpi::handle_by_name nosuch $root
bad vhpi::handle_by_index nosuch $root 0
bad vhpi::handle_by_index Decls nosuch 0
bad vhpi::handle_by_index Decls $root x
bad vhpi::handle_by_index Decls $root -1
bad vhpi::handle_by_index SigDecls $root 99
bad vhpi::handle_by_index ConstDecls $root 1
bad vhpi::iterate nosuch $root
bad vhpi::iterate Decls nosuch
bad vhpi::iterate Decls $s1
bad vhpi::get nosuch $s1
bad vhpi::get Size nosuch
bad vhpi::get Size $root
bad vhpi::get Size 0
bad vhpi::get_str nosuch $s1
bad vhpi::get_str Name nosuch
bad vhpi::get_str Name 0
bad vhpi::get_value nosuch
bad vhpi::get_value $root
bad vhpi::put_value nosuch 1 Deposit
bad vhpi::put_value $s1 1 nosuch
bad vhpi::put_value $s1 7 DepositPropagate
bad vhpi::put_value $s1 1 1
bad vhpi::put_value [vhpi::handle_by_name e $root] x Deposit
bad vhpi::put_value [vhpi::handle_by_name st $root] short Deposit
bad vhpi::assert nosuch
bad vhpi::assert 0 nosuch
bad vhpi::assert 0 Note "a note"
bad vhpi::assert 0 Warning "a warning"
bad vhpi::assert 0 0 "a note by number"
bad vhpi::assert 0 Error
bad vhpi::compare_handles nosuch $s1
bad vhpi::compare_handles $s1 nosuch
set dup [list $s1 $s1]
bad vhpi::compare_handles [lindex $dup 0] [lindex $dup 1]
unset s1 dup objects
EOF

nvc --std=2008 -a t.vhd -e t

# There is no design yet
nvc --std=2008 --vhpi-trace --do early.tcl >early.txt 2>&1
grep -v "^\*\* Debug\|^\*\* Error\|^VPI\|^VHPI\|^$\|= Note" early.txt >out.txt

# The trace has the names of the relations and properties.  The failed
# assertion with severity error at the end sets the exit status.
nvc --std=2008 --vhpi-trace -e t --do t.tcl >raw.txt 2>trace.txt && exit 1
nvc --std=2008 -e t --do t.tcl >plain.txt 2>/dev/null && exit 1
diff -u plain.txt raw.txt
grep -q "vhpi_handle type=vhpiSubpBody " trace.txt
grep -q "vhpi_get property=vhpiIsSharedP " trace.txt
test $(grep -o "type=vhpi[A-Za-z]*" trace.txt | sort -u | wc -l) -gt 130

sed -e "s/@0x[0-9a-f]*//g" -e "s/handle 0x0\$/handle (nil)/" raw.txt >>out.txt

diff -u $TESTDIR/regress/gold/tcl8.txt out.txt
