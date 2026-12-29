-- Operators of the IEEE packages
library ieee; use ieee.std_logic_1164.all; use ieee.numeric_std.all; use
   ieee.math_real.all;
entity numeric4 is end; architecture a of numeric4 is begin process variable
   u:unsigned(7 downto 0); variable s:signed(7 downto 0); variable
   v:std_logic_vector(7 downto 0); variable b:bit_vector(7 downto 0);
   variable i: integer; variable r: real;
 procedure ck(c:boolean; n:integer) is begin assert c report "bad " &
    to_string(n) severity failure; end; begin
 u:=x"f0"; s:=x"80"; ck(u+20=unsigned'(x"04"),1); ck(-s=x"80",2); ck(abs
    s=x"80",3); ck(s/2=-64,4); ck((s+1) mod 5=3,5); ck((s+1) rem 5=-2,6);
    ck(resize(s,4)="1000",7); ck(resize(s,10)="1110000000",8);
    ck(shift_right(s,3)=x"f0",9); ck(u*u=x"e100",10);
 ck((-7) mod 3=2 and (-7) rem 3=-1 and 7 mod (-3)=-2 and (-7)/2=-3,11);
    ck(2**10=1024 and 2.0**(-1)=0.5,12); b:=x"81"; ck((b sll 1)=x"02" and (b
    sra 1)=x"c0" and (b rol 1)=x"03" and (b ror 1)=x"c0" and (b sla
    1)=x"03",13); ck((b sll -1)=x"40",14);
 v:="1X0Z01LH"; ck(to_x01(v)="1X0X0101",15); ck((v?="1-0-01--")='1',16);
    ck(xor std_logic_vector'("1011")='1' and (and b)='0' and (or b)='1',17);
    ck(std_match(std_logic_vector'("1-0"),std_logic_vector'("110")),18);
    ck(is_x(v),19); ck((v(7) and '0')='0',20); ck(maximum(3,7)=7 and
    minimum(string'("abc"))='a',21);
 ck(to_hstring(u)="F0" and to_ostring(u)="360",22);
    ck(bit_vector'(x"F"&"01")="111101",23);
    ck(bit_vector'(12x"f")=bit_vector'("000000001111") and
    bit_vector'(4d"9")=bit_vector'("1001") and
    bit_vector'(6sx"9")=bit_vector'("111001"),24);
    ck(string'("abc")<string'("abd") and string'("ab")<string'("abc"),25);
    ck(16#ff.8#=255.5 and 2#1010#=10 and 1e3=1000,26);
 ck(integer(2.5)=3 and integer(-2.5)=-3,27); ck(floor(-1.5)=-2.0 and
    round(2.5)=3.0 and trunc(-1.5)=-1.0 and realmax(1.0,2.0)=2.0,28);
    ck(abs(sin(MATH_PI_OVER_2)-1.0)<1.0e-9,29);
    ck(to_integer(signed'("1001"))=-7,30); ck((u > 100) and not (u<100) and
    (u ?> 100)='1',31); ck(u srl 4=x"0f" and rotate_left(u,2)=x"c3",32);
 ck(find_leftmost(u,'0')=3 and find_rightmost(u,'1')=4,33); ck(true nand
    false,34); ck((true xnor false)=false,35); u:=(7|5=>'1', 3 downto 1=>'1',
    others=>'0'); ck(u=x"ae",36); (v(0),v(1)):=std_logic_vector'("10");
    ck(v(0)='1' and v(1)='0',37);
 wait; end process; end;
