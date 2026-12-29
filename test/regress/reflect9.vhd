-- Reflection and predefined array types
use std.reflection.all; entity reflect9 is end; architecture a of reflect9 is
   type r is record x:integer; y:boolean; end record; type e is (aa,bb);
begin process variable v: r:=(5,true); variable m: value_mirror; variable i:
   integer; variable s: string(1 to 0); type ia is array(1 to 3) of integer;
   variable z: ia:=(1,2,3); variable w: integer_vector(0 to 2):=(3,4,5);
   variable tv: time_vector(0 to 1):=(1 ns,2 ns); variable rv: real_vector(1
   to 2):=(1.0,2.5); variable bv: boolean_vector(0 to 1):=(true,false); begin
 m:=v'reflect; assert m.get_value_class=class_record severity failure; assert
    m.to_record.get("x").to_integer.value=5 severity failure;
 assert w(1 to 2)=(4,5) severity failure; assert tv(1)>tv(0) and rv(2)=2.5
    and maximum(w)=5 and (or bv) and minimum(rv)=1.0 severity failure; z(1 to
    2):=z(2 to 3); assert z=(2,3,3) severity failure; assert s="" and
    s'length=0 severity failure; for x in e loop i:=e'pos(x); end loop;
    assert i=1 severity failure; wait; end process; end;
