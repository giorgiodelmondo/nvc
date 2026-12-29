-- Subprograms, waveforms, loops and force
entity seq2 is end; architecture a of seq2 is signal s,q: integer:=0; signal
   b: bit; signal n: natural;
 function f(x:integer:=3; y:integer:=4) return integer is begin return
    x*10+y; end; function "+"(l:integer;r:boolean) return integer is begin if
    r then return l+1; end if; return l; end;
 procedure p(signal o: out integer; variable x: inout integer; constant d:
    time:=1 ns) is begin x:=x+1; o<=x; wait for d; o<=x+1 after 2 ns; end;
 pure function fact(n:natural) return natural is begin return 1 when n<2 else
    n*fact(n-1); end;
begin process variable v,k: integer:=0; variable l: string(1 to 3); begin
 assert f=34 and f(y=>1)=31 and f(5)=54 and (4+true)=5 and fact(6)=720
    severity failure; p(s,v); assert s=1 and now=1 ns severity failure; wait
    on s; assert s=2 and now=3 ns severity failure;
 s<=5 after 1 ns, 6 after 2 ns, 7 after 3 ns; wait for 1500 ps; s<=transport
    9 after 1 ns; wait for 500 ps; assert s=6 severity failure; wait for 1
    ns; assert s=9 and s'last_value=6 and s'last_event=500 ps severity
    failure; wait for 3 ns; assert s=9 severity failure;
 o: for i in 1 to 5 loop for j in 5 downto 1 loop next o when j=i; exit o
    when i=4 and j=5; k:=k+1; end loop; end loop; assert k=4+3+2 report
    integer'image(k) severity failure;
 v:=0; while true loop v:=v+1; exit when v=7; end loop; case v is when 1 to
    3|5=>k:=0; when 7=>k:=1; when others=>k:=2; end case; assert k=1 severity
    failure; b<='1'; wait until b='1' for 10 ns; assert b='1' and b'event and
    b'last_value='0' severity failure; wait until b='0' for 5 ns; assert
    b='1' and not b'event severity failure;
 v:=5 when b='1' else 6; assert v=5 severity failure; s<=force 3; wait for 0
    ns; assert s=3 severity failure; s<=11; wait for 1 ns; assert s=3
    severity failure; s<=release; wait for 1 ns; assert s=11 report
    integer'image(s) severity failure;
 with v select l:="abc" when 5, "xyz" when others; assert l="abc" severity
    failure; wait; end process; end;
