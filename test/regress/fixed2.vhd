-- Fixed and floating point, complex numbers
library ieee; use ieee.fixed_pkg.all; use ieee.float_pkg.all; use
   ieee.std_logic_1164.all; use ieee.numeric_std.all; use
   ieee.numeric_std_unsigned.all; use ieee.math_complex.all; use
   ieee.math_real.all;
entity fixed2 is end; architecture a of fixed2 is begin process variable u:
   ufixed(3 downto -4); variable s: sfixed(3 downto -4); variable f,g:
   float32; variable v: std_logic_vector(7 downto 0); variable c: complex;
   variable s1,s2: positive:=7; variable r: real;
 procedure ck(c:boolean; n:integer) is begin assert c report "bad " &
    to_string(n) severity failure; end; begin
 u:=to_ufixed(5.25,3,-4); ck(to_real(u)=5.25,1); ck(to_real(u+u)=10.5,2);
    s:=to_sfixed(-2.5,3,-4); ck(to_real(s*s)=6.25,3);
    ck(to_real(resize(s,2,-1))=-2.5,4); s:=to_sfixed(100.0,3,-4);
    ck(to_real(s)=7.9375,5); ck(to_slv(u)="01010100",6);
 f:=to_float(1.5); g:=to_float(-0.25); ck(to_real(f*g)=-0.375 and
    to_real(f+g)=1.25 and to_real(f/g)=-6.0,7); ck(f>g,8);
    ck(to_slv(f)=x"3fc00000",9); ck(to_real(sqrt(to_float(16.0)))=4.0,10);
    ck(to_integer(to_float(7.6))=8,11);
 v:=x"ff"; v:=v+1; ck(v=0,12); v:=std_logic_vector'(x"10")-1; ck(v=15,13);
    ck(to_integer(v)=15,14); c:=(3.0,4.0); ck(abs(c)=5.0,15); c:=c*conj(c);
    ck(c.re=25.0 and c.im=0.0,16); uniform(s1,s2,r); ck(r>0.0 and r<1.0,17);
    ck(isnan(f/f-f/f)=false,18); wait; end process; end;
