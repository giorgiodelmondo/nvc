set -xe

# All the elements of an array have the same subtype.  This is a warning as
# each element keeps its own length.
cat >a.vhd <<'END'
package p is
  type rec is record
    data  : bit_vector;
    dummy : integer;
  end record;
  type arr is array (natural range <>) of rec;
  constant a : arr := ( ("000", 0), ("111", 1) );
  constant b : arr := ( ("000", 0), ("11111", 1) );
  constant c : arr := ( 0 => (data => "00", dummy => 1),
                        1 => (dummy => 1, data => "1") );
end package;
END

nvc --std=2008 -a a.vhd 2>out.txt
grep "length 5 of element DATA does not match length 3" out.txt
grep "length 1 of element DATA does not match length 2" out.txt
test $(grep -c "Warning:" out.txt) = 2
