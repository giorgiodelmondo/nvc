-- Generic types, external names and conditional generate
library ieee; use ieee.std_logic_1164.all;
entity sub is generic(n:positive:=2; type t0; function inc(x:t0) return t0);
   port(i: in t0; o: out t0; z: inout std_logic; op: in bit:='1'; u: out
   bit_vector(n-1 downto 0)); end;
architecture x of sub is begin o<=inc(i); z<='Z' when op='1' else '0';
   u<=(others=>op); end;
library ieee; use ieee.std_logic_1164.all;
entity generate3 is end; architecture a of generate3 is function
   i1(x:integer) return integer is begin return x+1; end; signal a,b,c:
   integer:=0; signal z: std_logic; signal u: bit_vector(2 downto 0); signal
   d,e: std_logic_vector(7 downto 0); signal sel: integer range 0 to 3:=1;
   signal en: bit:='1';
begin z<='H'; g: for k in 0 to 1 generate signal m: integer; begin i0: if k=0
   generate s: entity work.sub generic map(n=>3,t0=>integer,inc=>i1) port
   map(a,m,z,u=>u); b<=m; elsif k=1 generate s: entity work.sub generic
   map(t0=>integer,inc=>i1) port map(i=>b,o=>c,z=>z,op=>en); end generate;
   end generate;
 with sel select d<=x"01" when 0, x"02" when 1|2, x"ff" when others; e<=d
    when sel=1 else x"00" when sel=2 else unaffected; bl: block signal q:
    integer:=0; begin q<=c+c when c<100 and c>-100; end block; cg: case 3
    generate when 1=>signal nn: bit; begin when 2 to 4=>signal nn: bit:='1';
    begin assert nn='1'; end; end generate;
 process begin a<=5; wait for 1 ns; assert b=6 and c=7 and z='H' and u="111"
    and d=x"02" and e=x"02" severity failure; en<='0'; sel<=3; wait for 1 ns;
    assert z='0' and d=x"ff" and e=x"02" severity failure; assert <<signal
    .generate3.bl.q: integer>>=14 severity failure; wait; end process; end;
