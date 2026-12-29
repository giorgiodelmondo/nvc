-- Generic packages, protected types, access types and files
package gp is generic(type e; w:integer); type arr is array(0 to w-1) of e;
   type st is protected procedure push(x:e); impure function pop return e;
   impure function sz return natural; end protected; end;
package body gp is type st is protected body variable a:arr; variable
   n:natural:=0; procedure push(x:e) is begin a(n):=x; n:=n+1; end; impure
   function pop return e is begin n:=n-1; return a(n); end; impure function
   sz return natural is begin return n; end; end protected body; end;
package ip is new work.gp generic map(e=>integer,w=>4);
use std.textio.all; entity protected20 is end; architecture a of protected20
   is package sp is new work.gp generic map(e=>string(1 to 2),w=>3); shared
   variable q: work.ip.st; type nd; type np is access nd; type nd is record
   v:integer; x:np; end record; type ft is file of integer;
begin process variable s:sp.st; variable h,p:np; variable l,m:line; variable
   i:integer; variable r:real; variable g:boolean; variable c:character; file
   f:ft; file tf:text; variable str:string(1 to 3); variable bv: bit_vector(3
   downto 0); begin
 q.push(3);q.push(4); assert q.pop=4 and q.sz=1 severity failure;
    s.push("ab"); assert s.pop="ab" severity failure; for k in 1 to 3 loop
    h:=new nd'(k,h); end loop; assert h.v=3 and h.x.x.v=1 and h.x.x.x=null
    severity failure; p:=h; h:=h.x; deallocate(p); assert p=null and h.v=2
    severity failure;
 file_open(f,"ha.bin",write_mode); write(f,7); write(f,-8); file_close(f);
    file_open(f,"ha.bin",read_mode); read(f,i); read(f,i); assert i=-8 and
    endfile(f) severity failure; file_close(f);
 file_open(tf,"ha.txt",write_mode); write(l,string'("12 -3.5 abc"));
    writeline(tf,l); write(l,5,right,4); hwrite(l,bit_vector'(x"a"));
    write(l,true); writeline(tf,l); write(tf,string'("x" & LF));
    file_close(tf); file_open(tf,"ha.txt",read_mode); readline(tf,l);
    read(l,i); read(l,r); assert i=12 and r=-3.5 severity failure; read(l,c);
    read(l,str); assert c=' ' and str="abc" severity failure; read(l,i,g);
    assert not g severity failure; readline(tf,l); assert l.all="   5Atrue"
    severity failure; readline(tf,l); assert endfile(tf) and l'length=1
    severity failure; swrite(m,"q"); assert m.all="q" severity failure; wait;
    end process; end;
