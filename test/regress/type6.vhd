-- Records with unconstrained elements, physical types and attributes
library ieee; use ieee.std_logic_1164.all; use ieee.numeric_std.all;
entity type6 is end; architecture a of type6 is
 type rec is record a : integer; b : std_logic_vector; c : string(1 to 2);
    end record;
 type m is array (natural range <>, natural range <>) of integer; type aa is
    array (natural range <>) of std_logic_vector;
 type col is (r,g,b); type ca is array (col) of integer; subtype gb is col
    range g to b; type ph is range 0 to 1000000 units u; ku=1000 u; end
    units;
 constant mm : m(0 to 1, 2 downto 0) := ((1,2,3),(4,5,6)); constant cc : ca
    := (g=>5, others=>1);
 signal s : rec(b(3 downto 0)) := (1,"1010","ab"); signal av : aa(0 to 2)(7
    downto 0) := (others=>x"5a");
begin process variable v : aa(0 to 1)(3 downto 0); variable l : integer;
   variable x: rec(b(3 downto 0)); variable p: ph; begin
 assert mm(1,2)=4 and mm(0,0)=3 and mm'length(2)=3 and mm'left(2)=2 severity
    failure; assert cc(r)=1 and cc(g)=5 severity failure;
 v := (0=>x"1", 1=>x"2"); assert v(1)="0010" and v'element'length=4 severity
    failure; x:=s; x.b(0):='1'; s<=x; av(1)(3 downto 0)<="1111"; wait for 1
    ns;
 assert s.b="1011" and av(1)=x"5f" and av(0)=x"5a" severity failure; assert
    gb'low=g and gb'pos(b)=2 and col'val(1)=g and col'succ(r)=g and
    col'image(b)="b" and col'value("G")=g severity failure;
 p:=2 ku + 5 u; assert p=2005 u and p/u=2005 and ku/u=1000 severity failure;
    assert integer'image(-5)="-5" and to_string(5)="5" and
    to_string(2.5,2)="2.50" and time'image(5 ns)="5000000 fs" severity
    failure;
 l:=0; for i in av'reverse_range loop l:=l*10+i; end loop; assert l=210
    severity failure; assert s.b'length=4 and s.b'ascending=false severity
    failure;
 wait; end process; end;
