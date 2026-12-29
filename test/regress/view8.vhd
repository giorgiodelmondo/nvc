-- Mode views, resolved subtypes and aliases
library ieee; use ieee.std_logic_1164.all; package pk is type iv is
   array(natural range <>) of integer; function rs(x:iv) return integer;
   subtype ri is rs integer; type rc is record a:std_logic; b:
   std_logic_vector(1 downto 0); end record; type rv is array(natural range
   <>) of rc; view mv of rc is a:in; b:out; end view; alias sv is
   mv'converse; end;
package body pk is function rs(x:iv) return integer is variable s:integer:=0;
   begin for i in x'range loop if x(i)>-100 then s:=s+x(i); end if; end loop;
   return s; end; end;
library ieee; use ieee.std_logic_1164.all; use work.pk.all; entity dev is
   port(p: view mv); end; architecture x of dev is begin p.b<=p.a & not p.a;
   end;
library ieee; use ieee.std_logic_1164.all; use work.pk.all; entity view8 is
   end; architecture a of view8 is signal r: ri; signal c:rc; signal w:
   std_logic_vector(3 downto 0); alias wh: std_logic_vector(1 downto 0) is
   w(3 downto 2); attribute k: string; attribute k of r: signal is "hey";
begin r<=3; r<=4; d: entity work.dev port map(c); w(1 downto 0)<="ZZ";
   w(0)<='1'; wh<="01";
 process begin c.a<='1'; wait for 1 ns; assert r=7 and c.b="10" and w="01Z1"
    and r'k="hey" severity failure; wait; end process; end;
