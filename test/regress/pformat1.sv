// Format specifier for assignment patterns
module pformat1; typedef enum {R,G} c_t; typedef struct {int a; c_t c; byte
   b[2];} s_t; s_t s='{1,G,'{2,3}}; int q[$]={1,2}; int aa[string]='{"k":1};
   c_t c=G; int u[2]='{5,6}; string t; string z="hi"; real r=0.5;
function void ck(string a,b); if (a!=b)
   $display("FAILED [%s] want [%s]",a,b); endfunction
initial begin ck($sformatf("%p",s),"'{a:1,c:G,b:'{2,3}}");
   ck($sformatf("%0p",q),"'{1,2}"); ck($sformatf("%p",aa),"'{\"k\":1}");
   ck($sformatf("%p",u),"'{5,6}"); ck($sformatf("%p",z),"\"hi\"");
   ck($sformatf("%p",r),"0.5"); $display("PASSED"); end endmodule
