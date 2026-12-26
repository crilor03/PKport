import struct,sys
sys.argv=[sys.argv[0]]+sys.argv[1:]
img=open(sys.argv[1],"rb").read()
X="xyzw"
def D(w): return "".join(X[i] for i in range(4) if w>>21&(8>>i))
def s11(v): return (v&0x7ff)-((v&0x400)<<1)
def up(w):
    fn=w&63; t,s,d=w>>16&31,w>>11&31,w>>6&31; b=X[w&3]; e="."+D(w)
    n={0:"ADD",1:"SUB",2:"MADD",3:"MSUB",4:"MAX",5:"MINI",6:"MUL"}
    if fn<0x1c: return f"{n[fn>>2]}{b}{e} f{d},f{s},f{t}{b}"
    m={0x1c:"MULq",0x1d:"MAXi",0x1e:"MULi",0x1f:"MINIi",0x20:"ADDq",0x21:"MADDq",0x22:"ADDi",0x23:"MADDi",0x24:"SUBq",0x25:"MSUBq",0x26:"SUBi",0x27:"MSUBi",0x28:"ADD",0x29:"MADD",0x2a:"MUL",0x2b:"MAX",0x2c:"SUB",0x2d:"MSUB",0x2e:"OPMSUB",0x2f:"MINI"}
    if fn<0x3c: return f"{m.get(fn,'?')}{e} f{d},f{s},f{t}"
    x=(w>>4&0x7c)|(w&3)
    if x==0x2f or x==0x30: return ""
    a={0:"ADDA",1:"SUBA",2:"MADDA",3:"MSUBA",6:"MULA"}
    if x>>2 in a: return f"{a[x>>2]}{b}{e} A,f{s},f{t}{b}"
    o={0x10:"ITOF0",0x11:"ITOF4",0x12:"ITOF12",0x13:"ITOF15",0x14:"FTOI0",0x15:"FTOI4",0x16:"FTOI12",0x17:"FTOI15",0x1c:"MULAq",0x1d:"ABS",0x1e:"MULAi",0x1f:"CLIP",0x20:"ADDAq",0x21:"MADDAq",0x22:"ADDAi",0x23:"MADDAi",0x28:"ADDA",0x29:"MADDA",0x2a:"MULA",0x2c:"SUBA",0x2d:"MSUBA",0x2e:"OPMULA"}
    return f"{o.get(x,hex(x))}{e} f{t},f{s}"
def lo(w,pc):
    if w in(0x8000033c,0): return ""
    op=w>>25; t,s,d=w>>16&31,w>>11&31,w>>6&31; i=s11(w); e="."+D(w); k=(w&0x7ff)|(w>>10&0x7800)
    if op==0: return f"LQ{e} f{t},{i}(i{s})"
    if op==1: return f"SQ{e} f{s},{i}(i{t})"
    if op in(4,5): return f"{'ILW' if op==4 else 'ISW'}{e} i{t},{i}(i{s})"
    if op in(8,9): return f"i{t}=i{s}{'+' if op==8 else '-'}{k}"
    f={0x10:"FCEQ",0x11:"FCSET",0x12:"FCAND",0x13:"FCOR"}
    if op in f: return f"{f[op]} {w&0xffffff:06x}"
    if op==0x1c: return f"FCGET i{t}"
    if op in(0x14,0x15,0x16,0x17,0x18,0x1a,0x1b): return f"flag{op:x} i{t},i{s}"
    b={0x20:"B",0x21:f"BAL i{t}",0x28:f"IBEQ i{t},i{s}",0x29:f"IBNE i{t},i{s}",0x2c:f"IBLTZ i{s}",0x2d:f"IBGTZ i{s}",0x2e:f"IBLEZ i{s}",0x2f:f"IBGEZ i{s}"}
    if op in b: return f"{b[op]} ->{pc+1+i:x}"
    if op==0x24: return f"JR i{s}"
    if op==0x25: return f"JALR i{t},i{s}"
    fn=w&63
    if fn in(0x30,0x31,0x34,0x35): return f"i{d}=i{s}{ {0x30:'+',0x31:'-',0x34:'&',0x35:'|'}[fn]}i{t}"
    if fn==0x32: return f"i{t}=i{s}+{(d&31)-((d&16)<<1)}"
    x=(w>>4&0x7c)|(w&3); fs,ft=X[w>>21&3],X[w>>23&3]
    q={0x30:f"MOVE{e} f{t},f{s}",0x31:f"MR32{e} f{t},f{s}",0x34:f"LQI{e} f{t},(i{s}++)",0x35:f"SQI{e} f{s},(i{t}++)",0x36:f"LQD{e} f{t},(--i{s})",0x37:f"SQD{e} f{s},(--i{t})",0x38:f"DIV f{s}{fs}/f{t}{ft}",0x39:f"SQRT f{t}{ft}",0x3a:f"RSQRT f{s}{fs}/f{t}{ft}",0x3b:"WAITQ",0x3c:f"MTIR i{t},f{s}{fs}",0x3d:f"MFIR{e} f{t},i{s}",0x3e:f"ILWR{e} i{t},(i{s})",0x3f:f"ISWR{e} i{t},(i{s})",0x64:f"MFP{e} f{t}",0x68:f"XTOP i{t}",0x69:f"XITOP i{t}",0x6c:f"XGKICK i{s}",0x7b:"WAITP"}
    return q.get(x,f"efu{x:x} f{s}")
for a in sys.argv[2:]:
    b,e=[int(x,16) for x in a.split(":")]
    for i in range(b,e):
        l,h=struct.unpack_from("<II",img,i*8)
        t="E " if h>>30&1 else "  "
        L=f"I={struct.unpack('<f',struct.pack('<I',l))[0]:g}" if h>>31 else lo(l,i)
        print(f"{i:3x} {t}{up(h&0x7ffffff):34}{L}")
    print()
