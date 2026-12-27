"""PE loading and code discovery for 32-bit x86 programs and their DLLs."""
import struct
from capstone import Cs, CS_ARCH_X86, CS_MODE_32
from capstone.x86 import *

class PE:
    """One module.  base: where to load it; a DLL is moved there with its relocations."""
    def __init__(s, path, base=None):
        d = s.raw = open(path, 'rb').read(); s.path = path
        u = lambda f, o: struct.unpack_from('<' + f, d, o)
        pe = u('I', 0x3c)[0]
        assert d[pe:pe+4] == b'PE\0\0' and u('H', pe+4)[0] == 0x14c, 'not a PE32 x86 file'
        n, opt = u('H', pe+6)[0], pe+24
        s.entry, s.pref = u('I', opt+16)[0], u('I', opt+28)[0]
        s.base = s.pref if base is None else base
        s.size = u('I', opt+56)[0]; s.entry += s.base
        s.img = bytearray(s.size); s.sections = []
        for i in range(n):
            b = opt + u('H', pe+20)[0] + 40*i
            vs, va, rs, rp = u('4I', b+8)
            s.img[va:va+min(rs, s.size-va)] = d[rp:rp+min(rs, s.size-va)]
            s.sections.append((d[b:b+8].rstrip(b'\0').decode(), s.base+va, max(vs, rs), u('I', b+36)[0]))
        dirs = [u('2I', opt+96+8*k) for k in range(16)]
        if s.base != s.pref:
            q, e = dirs[5][0], sum(dirs[5]); assert dirs[5][1], 'no relocations'
            while q < e:
                pg, sz = struct.unpack_from('<2I', s.img, q)
                if not sz: break
                for k in range(q+8, q+sz, 2):
                    v = struct.unpack_from('<H', s.img, k)[0]
                    if v >> 12 == 3: a = pg+(v & 0xfff); struct.pack_into('<I', s.img, a, (struct.unpack_from('<I', s.img, a)[0]+s.base-s.pref) & 0xffffffff)
                q += sz
        _, s.tstart, ts, _ = next(x for x in s.sections if x[0] == '.text'); s.tend = s.tstart + ts
        st = lambda r: bytes(s.img[r:s.img.index(0, r)]).decode('latin1')
        s.imports = {}; q = dirs[1][0]      # IAT address -> (dll, name)
        while True:
            oft, _, _, nm, ft = struct.unpack_from('<5I', s.img, q)
            if not nm: break
            k = 0
            while True:
                v = struct.unpack_from('<I', s.img, (oft or ft)+k)[0]
                if not v: break
                s.imports[s.base+ft+k] = (st(nm).lower(), f'#{v&0xffff}' if v >> 31 else st(v+2)); k += 4
            q += 20
        s.exports = {}
        if dirs[0][1]:
            q = dirs[0][0]; nf, nn, af, an, ao = struct.unpack_from('<5I', s.img, q+20)
            for k in range(nn):
                o = struct.unpack_from('<H', s.img, ao+2*k)[0]
                s.exports[st(struct.unpack_from('<I', s.img, an+4*k)[0])] = s.base+struct.unpack_from('<I', s.img, af+4*o)[0]
    def u32(s, a): return struct.unpack_from('<I', s.img, a-s.base)[0]
    def in_text(s, a): return s.tstart <= a < s.tend
    def has(s, a): return s.base <= a < s.base+s.size

JCC = {'jo','jno','jb','jae','je','jne','jbe','ja','js','jns','jp','jnp','jl','jge','jle','jg',
       'jecxz','jcxz','loop','loope','loopne'}
RN = {}
class Mem:
    __slots__ = ('segment', 'base', 'index', 'scale', 'disp')
class Op:
    __slots__ = ('type', 'size', 'reg', 'imm', 'mem')
class Ins:
    """What is needed of a capstone instruction, in a tenth of the memory."""
    __slots__ = ('address', 'size', 'mnemonic', 'op_str', 'operands', 'bytes')
    def __init__(s, i):
        s.address, s.size, s.mnemonic, s.op_str, s.bytes = i.address, i.size, i.mnemonic, i.op_str, bytes(i.bytes)
        ops = []
        for o in i.operands:
            q = Op(); q.type, q.size, q.reg, q.imm, q.mem = o.type, o.size, 0, 0, None
            if o.type == X86_OP_REG: q.reg = o.reg; RN.setdefault(o.reg, i.reg_name(o.reg))
            elif o.type == X86_OP_IMM: q.imm = o.imm
            else:
                w = q.mem = Mem(); r = o.mem; w.segment, w.base, w.index, w.scale, w.disp = r.segment, r.base, r.index, r.scale, r.disp
                for x in (r.segment, r.base, r.index):
                    if x and x not in RN: RN[x] = i.reg_name(x)
            ops.append(q)
        s.operands = ops
    def reg_name(s, r): return RN[r]

class Func:
    __slots__ = ('addr', 'insns', 'leaders', 'tables', 'bad', 'calls')
    def __init__(s, a): s.addr = a; s.insns = {}; s.leaders = {a}; s.tables = {}; s.bad = None; s.calls = set()

BADMN = {'in','out','insb','insd','outsb','outsd','arpl','bound','les','lds','hlt','iretd','into','aaa','aas','daa','das',
         'salc','ljmp','lcall','retf','sti','cli','enter','icebp','int1','aam','aad'}
def needs_flags(f, a):
    """Is a flag read from address a on before one is set?"""
    W = {'add','sub','cmp','test','and','or','xor','inc','dec','neg','shl','shr','sar','sal','imul','mul','adc','sbb','sahf','bt','bts','rol','ror','rcr','rcl','div','idiv'}
    while a in f.insns:
        i = f.insns[a]; mn = i.mnemonic
        if mn in ('adc','sbb','rcr','rcl','lahf') or (mn in JCC and mn not in ('loop','jecxz')) or mn.startswith('set'): return True
        if mn in W or mn in ('call','jmp') or mn.startswith('ret') or 'scas' in mn or 'cmps' in mn: return False
        a += i.size
    return False
class Analyzer:
    def __init__(s, pe, extra=()):
        s.pe = pe; s.md = Cs(CS_ARCH_X86, CS_MODE_32); s.md.detail = True
        s.cache = {}; s.entries = {}; s.funcs = {}; s.tablemem = {}; s.warn = []; s.eh = {}
        if pe.in_text(pe.entry): s.entries[pe.entry] = 'entry'
        for v in pe.exports.values():
            if pe.in_text(v): s.entries[v] = 'export'
        for e in extra:
            if pe.in_text(e): s.entries[e] = 'extra'
        s.cov = bytearray(pe.size); s.before = {}     # before: address -> the instruction that runs into it
        s.exceptions()
    def exceptions(s):
        """C++ exception tables: unwind and catch code is only reached through them.  s.eh: catch code -> its FuncInfo."""
        pe = s.pe; img = bytes(pe.img); p = img.find(struct.pack('<I', 0x19930520)); s.tries = []
        while p >= 0:
            a = pe.base+p
            ms, um, nt, tm = struct.unpack_from('<4I', img, p+4)
            if ms < 5000 and nt < 200 and pe.has(um) and (not nt or pe.has(tm)):
                for k in range(ms):
                    v = pe.u32(um+8*k+4)
                    if v and pe.in_text(v): s.entries.setdefault(v, 'unwind')
                for k in range(nt):
                    nc, ha = pe.u32(tm+20*k+12), pe.u32(tm+20*k+16)
                    for h in range(nc):
                        v = pe.u32(ha+16*h+12); s.entries.setdefault(v, 'catch'); s.eh[v] = a
                if nt: s.tries.append(a)
            p = img.find(struct.pack('<I', 0x19930520), p+4)
    def dis(s, a):
        i = s.cache.get(a, 0)
        if i == 0:
            i = None
            if s.pe.in_text(a):
                o = a-s.pe.base; r = next(s.md.disasm(bytes(s.pe.img[o:o+16]), a, 1), None)
                if r is not None: i = Ins(r)
            s.cache[a] = i
        return i
    def jump_table(s, f, ins, hist):
        """Return the address list of `jmp [reg*4+table]`, bounded by the guarding cmp where possible."""
        m = ins.operands[0].mem
        t = m.disp & 0xffffffff
        if not s.pe.in_text(t): return None
        idx, bound = m.index, None
        want = ins.reg_name(idx)
        full = {'e'+x+'x': x for x in 'abcd'}
        alias = lambda r: {r, full.get(r, '?')+'l', full.get(r, '?')+'x'}
        bytetab = None
        for p in reversed(hist[-14:]):
            ops = p.operands
            if p.mnemonic in ('mov','movzx') and ops[0].type == X86_OP_REG and p.reg_name(ops[0].reg) in alias(want) \
               and ops[1].type == X86_OP_MEM and s.pe.in_text(ops[1].mem.disp & 0xffffffff) and ops[1].size == 1 and (ops[1].mem.base or ops[1].mem.index):
                bytetab = ops[1].mem.disp & 0xffffffff
                want = p.reg_name(ops[1].mem.base or ops[1].mem.index)
            elif p.mnemonic == 'neg' and p is hist[-2] and ops[0].type == X86_OP_REG and p.reg_name(ops[0].reg) == want:       # memmove: index 0 down to -n
                res = []; a = t
                while len(res) < 8 and s.pe.in_text(v := s.pe.u32(a)): res.append(v); a -= 4
                s.tablemem[a+4] = t-a; return sorted(set(res))
            elif p.mnemonic == 'cmp' and ops[0].type == X86_OP_REG and ops[1].type == X86_OP_IMM \
                 and p.reg_name(ops[0].reg) in alias(want):
                bound = (ops[1].imm & 0xffffffff) + 1; break
            elif p.mnemonic == 'and' and ops[0].type == X86_OP_REG and ops[1].type == X86_OP_IMM \
                 and p.reg_name(ops[0].reg) in alias(want) and not bytetab:
                bound = (ops[1].imm & 0xffffffff) + 1; break
        if bound and bound > 4096: bound = None
        if bytetab and bound:
            o = bytetab-s.pe.base; b = s.pe.img[o:o+bound]
            s.tablemem[bytetab] = bound
            bound = max(b)+1
        res, a = [], t
        while len(res) < (bound or 1024):
            if a+4 > s.pe.base+s.pe.size: break
            v = s.pe.u32(a)
            if not s.pe.in_text(v) or (bound is None and (a in s.tablemem and a != t)):
                if bound is None: break
                res.append(None)
            else: res.append(v)
            a += 4
        if not any(res):
            res, bound = [], len(res)
            # memcpy idiom: index runs from 1, or from -n to -1, so slot 0 is not an entry
            for step in (4, -4):
                a = t+step
                while abs(a-t) <= 32 and s.pe.in_text(v := s.pe.u32(a)): res.append(v); a += step
                if res: break
        s.tablemem[t] = len(res)*4
        if bound is None: s.warn.append(f'{ins.address:x}: unbounded table {t:x}, {len(res)} entries guessed')
        return sorted({x for x in res if x})
    def explore(s, start):
        f = Func(start); work = [(start, ())]; ins, entries, lead = f.insns, s.entries, f.leaders
        while work:
            a, hist = work.pop(); hist = list(hist)
            while a not in ins:
                if a != start and a in entries:     # falls/jumps into another function: tail call
                    lead.add(a); break
                i = s.dis(a)
                if i is None: f.bad = f.bad or a; break
                ins[a] = i; hist.append(i)
                n = a+i.size; mn = i.mnemonic
                if mn == 'call':
                    if i.operands[0].type == X86_OP_IMM:
                        t = i.operands[0].imm & 0xffffffff
                        if s.pe.in_text(t): f.calls.add(t)
                elif mn == 'jmp':
                    op = i.operands[0]
                    if op.type == X86_OP_IMM:
                        t = op.imm & 0xffffffff; lead.add(t); work.append((t, hist[-14:]))
                    elif op.type == X86_OP_MEM and op.mem.scale == 4 and op.mem.index:
                        ts = s.jump_table(f, i, hist); f.tables[a] = ts or []
                        for t in ts or []: lead.add(t); work.append((t, hist[-14:]))
                    break
                elif mn in JCC:
                    t = i.operands[0].imm & 0xffffffff
                    lead.add(t); lead.add(n); work.append((t, hist[-14:]))
                elif mn.startswith('ret') or mn in ('iretd','hlt','int3','ud2'): break
                a = n
        return f
    def add_entries(s, todo):
        todo = list(todo); new = []; b = s.pe.base
        while todo:
            a = todo.pop()
            if a in s.funcs: continue
            f = s.funcs[a] = s.explore(a); new.append(f)
            for x, i in f.insns.items(): s.cov[x-b:x-b+i.size] = b'\1'*i.size; s.before[x+i.size] = i.mnemonic
            for t in f.calls:
                if t not in s.entries: s.entries[t] = 'call'
                if t not in s.funcs: todo.append(t)
        return new
    def ends_code(s, a):
        o = a-s.pe.base
        return s.pe.img[o-1] in (0x90, 0xcc, 0xc3) or s.pe.img[o-3] == 0xc2
    def plausible(s, a):
        f = s.explore(a)
        if f.bad: return False
        for i in f.insns.values():
            if i.mnemonic in BADMN: return False
            for o in i.operands:
                if o.type == X86_OP_REG:
                    if RN[o.reg] in ('cs','ds','es','fs','gs','ss'): return False
                elif o.type == X86_OP_MEM:
                    if o.size not in (1, 2, 4, 8, 10) and i.mnemonic != 'lea': return False
                    if o.mem.segment and RN[o.mem.segment] not in ('fs', 'ds', 'ss', 'es'): return False
        return True
    def analyze(s, log=lambda *a: None):
        pe = s.pe; b = pe.base; img = pe.img
        new = s.add_entries(list(s.entries)); cand = {}
        for nm, va, sz, fl in pe.sections:
            if nm in ('.rdata', '.data'):
                for (v,), a in zip(struct.iter_unpack('<I', img[va-b:va-b+(min(sz, pe.size-(va-b)) & ~3)]), range(va, va+sz, 4)):
                    if pe.in_text(v): cand.setdefault(v, f'data@{a:x}')
        refused = set()
        while True:
            log(len(s.funcs), 'functions')
            for f in new:       # code addresses held as constants
                for i in f.insns.values():
                    if i.mnemonic in JCC or i.mnemonic in ('call', 'jmp'): continue
                    for o in i.operands:
                        if o.type == X86_OP_IMM and pe.in_text(o.imm & 0xffffffff): cand[o.imm & 0xffffffff] = f'imm@{i.address:x}'
            more = []
            for v, why in sorted(cand.items()):
                if v in s.entries or v in refused: continue
                o = v-b; prev = img[o-1]
                if s.cov[o]:    # a function that an earlier one appeared to run into: give it its own entry
                    if (v % 16 == 0 and s.ends_code(v) and s.before.get(v) in (None, 'call', 'nop', 'int3', 'jmp', 'ret') or why.startswith('imm') and v in s.conts()) and s.plausible(v): more.append((v, why))
                    continue
                if (prev in (0x90, 0xcc, 0xc3) or v % 16 == 0 or img[o-3] == 0xc2 or why.startswith('imm') or s.cov[o-1]):
                    if s.plausible(v): more.append((v, why))
                    else: refused.add(v)
            if not more:        # code nothing points to: after padding, at 16-byte alignment
                p = s.cov.find(0, pe.tstart-b); end = pe.tend-b
                while 0 <= p < end:
                    e = s.cov.find(1, p); e = end if e < 0 else min(e, end); g = p
                    while g < e:
                        while g < e and img[g] in (0x90, 0xcc): g += 1
                        if g >= e: break
                        t = next((t for t, n in s.tablemem.items() if t-b <= g < t-b+n), None) if s.near_table(g) else None
                        if t is not None: g = t-b+s.tablemem[t]; continue
                        if g % 16 == 0 and g+b not in refused:
                            if s.ends_code(g+b) and s.plausible(g+b): more.append((g+b, 'gap')); break
                            refused.add(g+b)
                        g = (g | 15)+1
                    p = s.cov.find(0, e)
            if not more: break
            for v, why in more: s.entries.setdefault(v, why)
            new = s.add_entries([v for v, _ in more])
        # re-explore with the complete entry set so shared tails become tail calls
        s.funcs = {a: s.explore(a) for a in sorted(s.entries)}
        # A constant that happens to point into the middle of a function splits it. That only matters when a flag is alive there.
        keep = s.conts()
        drop = [a for a, f in s.funcs.items() if s.entries[a][:4] in ('data', 'imm@', 'gap') and a not in keep and needs_flags(f, a)]
        for a in drop: del s.entries[a]
        if drop: s.funcs = {a: s.explore(a) for a in sorted(s.entries)}
        s.dropped = drop
        s.cache = None
        return s
    def near_table(s, g):
        if getattr(s, '_nt', None) != len(s.tablemem):
            s._nt = len(s.tablemem); s._tb = set()
            for t, n in s.tablemem.items(): s._tb.update(range((t-s.pe.base) >> 6, ((t-s.pe.base+n) >> 6)+1))
        return g >> 6 in s._tb
    def conts(s):
        """Where execution goes on after a catch block: the address its code returns in eax."""
        r = set()
        for a in s.eh:
            f = s.funcs.get(a)
            for i in f.insns.values() if f else ():
                if i.mnemonic == 'mov' and i.operands[0].type == X86_OP_REG and RN[i.operands[0].reg] == 'eax' and i.operands[1].type == X86_OP_IMM \
                   and s.pe.in_text(i.operands[1].imm & 0xffffffff): r.add(i.operands[1].imm & 0xffffffff)
        return r
