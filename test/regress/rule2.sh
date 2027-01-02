set -e

# Broken rules of VHDL are warnings and only errors with --strict.  Some
# which are often broken without any harm are only reported with --strict.

n=0
std=2008
check() {  # kind, message, source from standard input
  n=$((n + 1))
  cat >t$n.vhd
  nvc --std=$std --work=w$n -a t$n.vhd >log 2>&1 || { cat log; exit 1; }
  if [ $1 = warn ]; then
    grep -q "Warning: .*$2" log || { echo "no warning: $2"; cat log; exit 1; }
  elif grep -q "Warning" log; then
    cat log; exit 1
  fi
  if nvc --strict --std=$std --work=s$n -a t$n.vhd >log 2>&1; then
    echo "accepted with --strict: $2"; exit 1
  fi
  grep -q "Error: .*$2" log || { echo "no error: $2"; cat log; exit 1; }
}

check warn "does not contain any design unit" <<'END'
-- nothing
END
check warn "ONE already declared in this region" <<'END'
package p is
  type t is (one, two);
  function one return t;
end package;
package body p is
  function one return t is begin return two; end function;
end package body;
END
check warn "specification of attribute A for signal must come before" <<'END'
package p is
  attribute a : integer;
  signal s1, s2 : bit;
  attribute a of others : signal is 1;
  attribute a of s2 : signal is 2;
end package;
END
check strict "BASE attribute is allowed only as the prefix" <<'END'
package p is
  alias t is natural'base;
end package;
END
check strict "missing body for package Q" <<'END'
entity e is
  package q is
    function f return integer;
  end package;
end entity;
END
check strict "missing body for function F" <<'END'
entity e is
  function f return integer;
end entity;
END
check warn "duplicate alternative label L" <<'END'
entity e is
  generic (n : integer := 0);
end entity;
architecture a of e is
begin
  g: if l: n = 0 generate
  elsif l: n = 1 generate
  end generate;
end architecture;
END
check strict "incomplete type NODE does not have a full declaration" <<'END'
package p is
  type node;
  type ptr is access node;
end package;
END
check strict "access type P cannot designate protected type" <<'END'
package pack is
  type t;
  type p is access t;
  type t is protected
  end protected;
end package;
package body pack is
  type t is protected body
  end protected body;
end package body;
END
check warn "the subtype of an allocator may not have a resolution" <<'END'
package p is
  type iv is array (natural range <>) of integer;
  function r (v : iv) return integer;
  type ptr is access integer;
end package;
package body p is
  function r (v : iv) return integer is begin return 0; end function;
  procedure q is
    variable x : ptr := new r integer;
  begin
  end procedure;
end package body;
END
check strict "prefix of attribute 'RANGE must be an array" <<'END'
package p is
  type t is range integer'range;
end package;
END
check warn "is outside the range of INTEGER" <<'END'
package p is
  type t is range -integer'low to integer'high units fs; end units;
end package;
END
check warn "opposite direction to the index range of the aggregate" <<'END'
entity e is end entity;
architecture a of e is
  signal b : bit_vector(2 downto 0);
  signal s : bit_vector(7 downto 0) := (3 to 5 => b, others => '1');
begin
end architecture;
END

check strict "must be a static signal name" <<'END'
entity e is port (s : in bit_vector(1 to 3)); end entity;
architecture a of e is
begin
  process (s) begin
    for i in s'range loop
      if s(i)'event then report "event"; end if;
    end loop;
  end process;
end architecture;
END
check strict "must be in the declarative part of the entity" <<'END'
entity e is port (s : in bit); end entity;
architecture a of e is
  attribute x : string;
  attribute x of s : signal is "1";
begin
end architecture;
END
check strict "cannot depend on a generic" <<'END'
entity e is
  generic (g : string := "yes");
  attribute x : string;
  attribute x of e : entity is g;
end entity;
END
check strict "null range is only allowed when it is the single" <<'END'
package p is
  type t is array (1 to 1) of integer;
  constant c : t := (1 to 0 => 16, 1 => 12);
end package;
END
check strict "denotes the component declaration" <<'END'
entity sub is end entity;
architecture a of sub is begin end architecture;
entity e is end entity;
use work.all;
architecture a of e is
  component sub is end component;
begin
  u : entity sub(a);
end architecture;
END
std=1993
check strict "universal integer bound must be numeric" <<'END'
package p is
  type t is array (3 downto -4) of bit;
end package;
END
check warn "may not contain a quotation mark" <<'END'
package p is
  constant c : string := %a " b%;
end package;
END
