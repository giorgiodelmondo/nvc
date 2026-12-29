-- Conditional analysis and result size
use std.env.all; entity vhdl19x1 is generic(g:integer:=4); end; architecture
   a of vhdl19x1 is type r is record x:integer; y:bit_vector; end record;
   function mk(n:natural) return bv of bit_vector is begin return
   bv'(bv'range=>'1'); end;
begin process variable q: r(y(1 downto 0)); variable d: string(1 to
   g):="abcd"; variable tm: time_record; constant c: bit_vector(1 to
   5):=mk(1); type e is (aa,bb); variable k: integer; begin
`if VHDL_VERSION >= "2019" then
 k:=1;
`else
 k:=2;
`end if
 assert k=1 and c="11111" severity failure; q:=(x=>1,y=>"10"); assert
    r'(3,"1")=r'(3,"1") severity failure; assert getenv("NOPE_X")="" severity
    failure; tm:=localtime; assert to_string(bb)="bb" severity failure;
    assert e'image(e'low)="aa" severity failure; finish; end process; end;
