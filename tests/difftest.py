"""Differential test: run the game's own register/ALU/x87 instructions on real x86 semantics (Rosetta)
and through the translator, then compare registers and defined flags."""
import sys, os, subprocess, random
R = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); sys.path.insert(0, R+'/tools')
from recomp import *
OK = {'add','sub','adc','sbb','cmp','test','and','or','xor','inc','dec','neg','not','shl','sal','shr','sar','rol','ror','rcr','imul','mul',
      'mov','movzx','movsx','cdq','cwde','bt','bts','xchg','lea','sahf','lahf','clc','div','idiv'}
FL = {'cf':1,'zf':0x40,'sf':0x80,'of':0x800}
def defined(mn, ops, i):
    a = 0x8c1
    if mn in ('mul','imul'): return 0x801
    if mn in ('div','idiv'): return 0
    if mn in ('bt','bts'): return 1
    if mn in ('shl','sal','shr','sar','rol','ror','rcr'):
        one = len(ops) < 2 or (ops[1].type == X86_OP_IMM and ops[1].imm == 1)
        if mn in ('rol','ror','rcr'): return 0x801 if one else 1
        return a if one else a & ~0x800
    return a
def main():
    pe = PE(sys.argv[1]); A = Analyzer(pe).analyze(); X = Translator(A)
    forms = {}
    for f in A.funcs.values():
        if A.entries[f.addr] == 'gap': continue
        for i in f.insns.values():
            if i.mnemonic not in OK: continue
            if any(o.type == X86_OP_MEM for o in i.operands) and i.mnemonic != 'lea': continue
            if 'sp' in i.op_str: continue
            forms.setdefault((i.mnemonic, i.op_str), (f, i))
    forms = sorted(forms.items()); random.seed(1)
    if len(forms) > 6000: forms = [x for x in forms if x[0][0] not in ('mov','lea')] + [x for x in forms if x[0][0] in ('mov','lea')][:1000]
    n = len(forms); asm = ['.intel_syntax noprefix', '.text']; cc = ['#include "recomp.h"']
    # state layout: eax ecx edx ebx esp ebp esi edi flags
    for k, ((mn, op), (f, i)) in enumerate(forms):
        txt = f'{mn} {op}'
        if mn == 'lea': txt = txt.replace('[', '[')
        asm += [f'.globl _x{k}', f'_x{k}:', 'push rbx','push rbp','push rdi','mov r8, rdi','mov eax,[r8+32]','push rax','popfq',
                'mov eax,[r8]','mov ecx,[r8+4]','mov edx,[r8+8]','mov ebx,[r8+12]','mov ebp,[r8+20]','mov esi,[r8+24]','mov edi,[r8+28]',
                txt, 'mov [r8],eax','mov [r8+4],ecx','mov [r8+8],edx','mov [r8+12],ebx','mov [r8+20],ebp','mov [r8+24],esi','mov [r8+28],edi',
                'pushfq','pop rax','mov [r8+32],eax','pop rdi','pop rbp','pop rbx','ret']
        body = X.insn(f, i)
        cc.append(f'static void x{k}(CPU*c,u8*m,u32*fl){{u32 cf=*fl&1,zf=*fl>>6&1,sf=*fl>>7&1,of=*fl>>11&1; {body} *fl=cf|zf<<6|sf<<7|of<<11;}}')
    common = '''
#include <stdio.h>
static unsigned rs=12345; static unsigned rnd(void){rs^=rs<<13;rs^=rs>>17;rs^=rs<<5; return rs;}
static const unsigned sp[]={0,1,2,0x7f,0x80,0xff,0x7fff,0x8000,0xffff,0x7fffffff,0x80000000u,0xffffffffu,31,32,0x55aa};
static unsigned val(void){unsigned r=rnd(); return r%3?rnd():sp[(r>>8)%15];}
static void state(unsigned*s,int isdiv){for(int k=0;k<8;k++)s[k]=val(); s[4]=0; s[8]=(rnd()&0x8c1)|0x202;
  if(isdiv){s[2]=isdiv==1?0:((int)s[0]>>31); for(int k=1;k<8;k++)if(k!=2&&s[k]==0)s[k]=7; if(isdiv==2) for(int k=1;k<8;k++)if(k!=2&&s[k]==~0u)s[k]=3;}}
'''
    kind = lambda mn: 1 if mn == 'div' else 2 if mn == 'idiv' else 0
    # an 8/16-bit div can overflow and fault on x86: keep to 32-bit divides by a register other than eax/edx
    info = [(kind(mn), defined(mn, i.operands, i)) for (mn, op), (f, i) in forms]
    tbl = 'static const struct{int d;unsigned fm;}info[]={' + ','.join(f'{{{d},{m}}}' for d, m in info) + '};\n'
    out = '''for(int k=0;k<N;k++){for(int t=0;t<40;t++){unsigned s[9];state(s,info[k].d); CALL; s[8]&=info[k].fm;
   printf("%d %d",k,t);for(int j=0;j<9;j++)if(j!=4)printf(" %x",s[j]);printf("\\n");}} return 0;}'''
    b = R+'/build/test'; os.makedirs(b, exist_ok=True)
    open(b+'/x.s','w').write('\n'.join(asm)+'\n')
    open(b+'/xm.c','w').write(common+tbl+f'#define N {n}\n'+''.join(f'void x{k}(unsigned*);' for k in range(n))+
        'static void(*const t_[])(unsigned*)={'+','.join(f'x{k}' for k in range(n))+'};\nint main(){'+out.replace('CALL','t_[k](s)'))
    open(b+'/cm.c','w').write('\n'.join(cc)+common+tbl+f'#define N {n}\n_Noreturn void rc_trap(CPU*c,u32 a,const char*w){{printf("trap %x %s\\n",a,w);__builtin_trap();}}\n'
        'static void(*const t_[])(CPU*,u8*,u32*)={'+','.join(f'x{k}' for k in range(n))+'};\nint main(){'+
        out.replace('CALL','CPU c={0};memcpy(&c,s,32);t_[k](&c,0,&s[8]);memcpy(s,&c,32)'))
    run = lambda *a: subprocess.run(a, check=True)
    run('clang','-arch','x86_64','-w','-o',b+'/x86',b+'/xm.c',b+'/x.s')
    run('clang','-O1','-fwrapv','-fno-strict-aliasing','-w','-I'+R+'/runtime','-o',b+'/rec',b+'/cm.c')
    x = subprocess.run([b+'/x86'], capture_output=True, text=True); y = subprocess.run([b+'/rec'], capture_output=True, text=True)
    print('forms', n, 'cases', n*40, 'x86 exit', x.returncode, 'recomp exit', y.returncode)
    xl, yl = x.stdout.splitlines(), y.stdout.splitlines(); bad = {}
    for p, q in zip(xl, yl):
        if p != q: bad.setdefault(int(p.split()[0]), []).append((p, q))
    print('compared', min(len(xl), len(yl)), 'mismatching forms', len(bad))
    for k in list(bad)[:15]: print(forms[k][0], '\n   x86   ', bad[k][0][0], '\n   recomp', bad[k][0][1])
    sys.exit(bool(bad) or len(xl) != n*40 or len(yl) != n*40)
main()
