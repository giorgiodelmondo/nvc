set -xe

# An aggregate whose type comes from an undeclared name
cat >a.vhd <<'END'
entity a is
end entity;
architecture test of a is
  procedure p (variable msg : undefined_type) is
  begin
    msg.all := (msg'range => ' ');
  end procedure;
begin
end architecture;
END

! nvc -a a.vhd 2>out.txt
grep "no visible declaration for UNDEFINED_TYPE" out.txt
! grep "invalid type kind" out.txt
