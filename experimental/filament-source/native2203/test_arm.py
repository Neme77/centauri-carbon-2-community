"""New native bindings only. ARM fixture, no network, USB, shell or device.
Run with the unstripped module, local controller and matching configuration.
The controller is never started. Emulation stops before any cleaning body.
"""
import io
import struct
from pathlib import Path
from elftools.elf.elffile import ELFFile
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM, UC_HOOK_CODE
from unicorn import arm_const as arm
from prepare import CONFIG, PRINTER, SITES, digest, require

SP, FP, LR, PC = (getattr(arm, "UC_ARM_REG_"+r) for r in ("SP","R11","LR","PC"))
R0, R1, R2, R3, R4 = (arm.UC_ARM_REG_R0+i for i in range(5))
S = 0x3200000
SD, STATS, DISPATCH, DEV, PROTO = (0x3000000+i*0x2000 for i in range(5))
STATUS = PROTO+0xe8
# Real method prologues and calls in outside-to-inside order.
CALLS = [
    (0x4c5ba8, 0xb84), (0x1a2d9c, 0x188), (0x1ab914, 0x94c),
    (0x1bde0c, 0x50), (0x3f4f7c, 0x48), (0x3e8778, 0x38),
    (0x3e8ddc, 0x168), (0x654d30, 0x30), (0x1a2c5c, 0xc4),
    (0x1ab914, 0x94c), (0x1bde0c, 0x50), (0x60dac8, 0x48), (0x5ded6c, 0x38)
]
# ARM PC at the first unmodified instruction after each observed event.
RESUME = {name: va+8 for name,(va,_) in SITES.items()}
RESUME["residual"] = 0x5f9284


def u32(x):
    return struct.pack("<I", x)


class Machine:
    def __init__(self, printer, cfg, module):
        require(digest(printer)==PRINTER and digest(cfg)==CONFIG, "wrong fixture")
        raw, = [s[3:] for s in cfg.splitlines() if s.startswith(b"S9=")]
        self.lines=raw.replace(b"\\n", b"\n").splitlines()
        self.t=10.0
        self.u=u=Uc(UC_ARCH_ARM,UC_MODE_ARM)
        self.r, self.w = u.reg_read, u.reg_write
        self.w(arm.UC_ARM_REG_C1_C0_2,0xf<<20)
        self.w(arm.UC_ARM_REG_FPEXC,1<<30)
        u.mem_map(0x10000,0xd00000)
        u.mem_map(0x2000000,0x100000)
        u.mem_map(SD,0x50000)
        u.mem_map(S-0x20000,0x20000)
        # No initializers. Only local ARM code and statically resolved data.
        for blob in (printer,module):
            elf=ELFFile(io.BytesIO(blob))
            bias=0x2000000 if elf["e_type"]=="ET_DYN" else 0
            for ph in elf.iter_segments():
                if ph["p_type"]=="PT_LOAD":
                    u.mem_write(bias+ph["p_vaddr"],ph.data())
        rel=elf.get_section_by_name(".rel.dyn")
        if rel:
            for entry in rel.iter_relocations():
                if entry["r_info_type"]==23:  # R_ARM_RELATIVE
                    p=bias+entry["r_offset"]
                    self.write(p,bias+self.word(p))
        tab=elf.get_section_by_name(".symtab")
        self.sym={s.name:s["st_value"]+bias for s in tab.iter_symbols() if s.name}
        for name,(pc,code) in SITES.items():
            require(u.mem_read(pc,8)==bytes.fromhex(code), name+" input")
            # Model the existing reactor's 8-byte dispatch in volatile guest RAM.
            u.mem_write(pc,u32(0xe51ff004)+u32(self.sym["feed_entry_"+name]))
        def clock(uc,pc,size,user):
            self.w(arm.UC_ARM_REG_D0,struct.unpack("<Q",struct.pack("<d",self.t))[0])
            self.w(PC,self.r(LR))
        u.hook_add(UC_HOOK_CODE,clock,begin=0x35cfc0,end=0x35cfc0)
        # Stop on entry, including previously translated Unicorn blocks.
        for pc in (0x5f928c,0x5f9518):
            u.hook_add(UC_HOOK_CODE,lambda uc,*args:uc.emu_stop(),begin=pc,end=pc)
        self.write(SD+0x10,STATS)
        self.write(SD+0x20,DISPATCH)
        self.write(DEV,PROTO)
        self.write(DEV+0x3c8,1)
        self.write(STATUS+0x610,0xffffffff)
        self.byte(STATUS+0x88,1)
        self.byte(STATUS+0x61a,1)
        self.byte(SD+0x1c9,1)

    def word(self,p):
        return struct.unpack("<I", self.u.mem_read(p,4))[0]

    def write(self,p,value):
        self.u.mem_write(p,u32(value))

    def byte(self,p,value):
        self.u.mem_write(p,bytes([value]))

    def run(self,pc,until=0,count=35000):
        self.u.emu_start(pc,until,count=count)
        if until:
            require(self.r(PC)==until, f"unexpected ARM exit {self.r(PC):x} from {pc:x}")

    def event(self,name,r0=0,sd=SD):
        self.w(SP,S-0x5000)
        self.w(FP,S-4)
        self.w(LR,0x1234)
        self.w(R0,r0)
        self.w(R1,0x546)
        self.w(R2,0x032)
        self.w(arm.UC_ARM_REG_D0,0x1234567890abcdef)
        self.write(S-4-0x230,sd)
        self.write(S-4-0x2520,sd)
        self.write(S-4-0x40,DEV)
        self.run(SITES[name][0],RESUME[name])
        require(self.r(LR)==0x1234 and self.r(R1)==0x546 and self.r(R2)==0x032 and
                self.r(arm.UC_ARM_REG_D0)==0x1234567890abcdef, name+" preserved ABI")
        if name=="sample":
            require(self.r(R3)==(r0^1) and self.r(R0)==r0,"read result")
        elif name=="start":
            require(self.r(R3)==S-4-0x2014,"start continuation")
        elif name=="open":
            require(self.r(R0)==self.r(R3)==S-4-0x22c,"open continuation")
        else:
            require(self.r(FP)==S-0x5004 and self.word(self.r(FP))==0x1234 and
                    self.r(R0)==r0,"method prologue "+name)

    def poll(self,ok=1,delta=0.1):
        self.t+=delta
        self.event("sample",ok)

    def job(self,pre=2,post=True):
        for _ in range(pre):
            self.poll()
        self.event("open")
        self.event("start")
        if post:
            self.poll()

    def cleanup(self,line=b"G180 S9",change="",manual=False):
        self.w(SP,S)
        self.w(FP,0)
        self.w(LR,0x1234)
        frames=[]
        data=SD+0x20000
        def string(obj,s):
            nonlocal data
            self.write(obj,data)
            self.write(obj+4,len(s))
            self.u.mem_write(data,s+b"\0")
            data+=len(s)+1
        # Run real frame setup, BL and BLX. Supply arguments, parsed vectors
        # and target objects instead of executing parsing or any motion.
        if not manual:
            for i,(base,off) in enumerate(CALLS):
                self.run(base,count=4 if i==0 else 3)
                f=self.r(FP)
                frames.append(f)
                if i==0:
                    string(f-0x2500,line)
                    self.write(f-0x2520,SD)
                if i==1:
                    self.write(f-0x94,frames[0]-0x2500)
                if i in (2,9):
                    self.write(f-0x358,DISPATCH)
                if i==6:
                    self.write(f-0x40,9)
                if i==9:
                    v=frames[8]-0x10
                    self.write(f-0x35c,v)
                    block=SD+0x10000
                    self.write(v,block)
                    self.write(v+4,block+len(self.lines)*24)
                    self.write(f-0x2a8,block+10*24)
                    for j,s in enumerate(self.lines):
                        string(block+j*24,s)
                expected=CALLS[i+1][0] if i+1<len(CALLS) else 0x5f91ec
                if i in (3,10):
                    self.w(R4,expected)
                self.run(base+off,count=1)
                require(self.r(PC)==expected, f"unexpected call at {base+off:x}")
            if change=="nested":
                self.write(frames[6],0x1234)
            if change=="frame":
                self.write(frames[6]-4,0)
            if change=="slot":
                self.write(frames[6]-0x40,8)
            if change=="dispatcher":
                self.write(frames[2]-0x358,DISPATCH+4)
            if change=="index":
                self.write(frames[9]-0x2a8,SD+0x10000+11*24)
        self.w(R0,DEV)
        self.w(R1,SD+0x14000)
        # Run ELEGOO's actual FDS method through all three original predicates.
        self.run(0x5f91ec)
        pc=self.r(PC)
        require(pc in (0x5f928c,0x5f9518),f"unexpected cleanup branch {pc:x}")
        return "body" if pc==0x5f928c else "return"


def exercise(printer,config,module,record):
    """Run each new case in a fresh guest. Never resume a previous test."""
    def case(name,expected,*,pre=2,post=True,before=None,after=None,**kw):
        m=Machine(printer,config,module)
        if before:
            before(m)
        m.job(pre,post)
        if after:
            after(m)
        actual=m.cleanup(**kw)
        require(actual==expected, f"{name}: {actual}, expected {expected}")
        record(name,actual)

    def duration(m):
        for _ in range(50):
            m.poll(delta=0.185)
    case("positive external replies across job", "return", after=duration,
         line=b"  G180   S9  ; end of print\r")
    case("no FDS observation until job in progress","body",pre=0)
    case("one pre-open FDS reply only","body",pre=1)
    case("no successful read after start","body",post=False)
    case("clock reversal","body",after=lambda m:setattr(m,"t",1.0))
    case("gap at residual command","body",after=lambda m:setattr(m,"t",m.t+2.01))
    case("missed sampling interval followed by recovery","body",
         after=lambda m:(m.poll(delta=2.5),m.poll(),m.poll()))
    case("failure masked by stock retry counter","body",
         after=lambda m:(m.poll(ok=0),m.poll(),m.poll()))
    case("Canvas controller selected then disconnected","body",
         after=lambda m:(m.event("canvas"),m.poll(),m.poll()))
    case("Canvas transport at file open","body",before=lambda m:m.write(DEV+0x3c8,0),
         after=lambda m:(m.write(DEV+0x3c8,1),m.poll(),m.poll()))
    case("Canvas connected at cleanup","body",after=lambda m:m.byte(STATUS+0x6c,1))
    case("recovered physical Canvas disconnect","body",
         after=lambda m:(m.byte(STATUS+0x6c,1),m.poll(),m.byte(STATUS+0x6c,0),m.poll(),m.poll()))
    case("FDS previously detected real filament","body",
         after=lambda m:(m.byte(STATUS+0xa5,1),m.poll(),m.byte(STATUS+0xa5,0),m.poll(),m.poll()))
    case("changed mode during final parking","body",after=lambda m:m.write(DEV+0x3c8,0))
    case("channel mapping still present","body",after=lambda m:m.write(DEV+0x14c,DEV+0x200))
    for tray in range(4):
        case(f"previous in-job tray {tray}","body",
             after=lambda m:(m.write(STATUS+0x610,tray),m.poll(),m.write(STATUS+0x610,0xffffffff),
                             m.poll(),m.poll()))
    for name in ("table","used","switch","load","unload","reset","finish"):
        case("native "+name+" callback","body",after=lambda m:m.event(name))
    case("separate pause without restart","body",after=lambda m:m.event("pause",STATS))
    case("continued print, no fresh sample after resume","body",
         after=lambda m:(m.event("pause",STATS),m.event("start")))
    case("same file after pause with new positive reply","return",
         after=lambda m:(m.event("pause",STATS),m.write(SD+0x1b0,100),m.event("start"),m.poll()))
    case("signal loss during pause remains sticky","body",
         after=lambda m:(m.event("pause",STATS),m.event("canvas"),m.poll(),m.poll(),m.event("start"),m.poll()))
    case("power loss resume flag cleared after start","body",before=lambda m:m.byte(SD+0x64,1),
         after=lambda m:m.byte(SD+0x64,0))
    case("nonzero initial offset","body",before=lambda m:m.write(SD+0x1b0,32))
    case("overlapping open","body",after=lambda m:(m.event("open"),m.event("start"),m.poll()))
    case("reprint after a rejected job has its own generation","return",
         after=lambda m:(m.event("table"),m.event("finish"),m.job()))
    case("wrong PrintStats owner","body",after=lambda m:m.write(SD+0x10,STATS+4))
    case("not an active SD line","body",after=lambda m:m.byte(SD+0x1c9,0))
    case("manual during external job","body",manual=True,line=b"FDS_CLEAN_REMAINING_FILAMENT")
    case("other macro","body",line=b"G180 S915")
    case("extra parameter","body",line=b"G180 S9 P1")
    case("embedded newline","body",line=b"G180 S9\nM400")
    for fault in ("nested","frame","slot","dispatcher","index"):
        case("unverified "+fault,"body",change=fault)
    case("customized macro","body",after=lambda m:m.lines.__setitem__(7,b"G1 Y258 F3000"))
    case("duplicated cleaning command in macro","body",after=lambda m:m.lines.append(m.lines[10]))
    case("overlapping controller callbacks","body",after=lambda m:m.write(m.sym["lock"],1))
    case("missed callback on device thread","body",after=lambda m:m.write(m.sym["dropped"],1))
    for field,value,name in [(0x88,0,"disconnected"),(0xa5,1,"filament sensed"),(0x61a,0,"no residue")]:
        # A stock false condition must not enter the extension at all.
        def untouched(m):
            m.byte(STATUS+field,value)
            def unexpected(*args):
                raise AssertionError("stock negative predicate reached the feed adapter")
            pc=SITES["residual"][0]
            m.u.hook_add(UC_HOOK_CODE,unexpected,begin=pc,end=pc)
        case("stock bypass "+name,"return",after=untouched)
    m=Machine(printer,config,module)
    m.job()
    require([m.cleanup(line=b"G180 S9\r") for _ in range(2)]==["return","body"],"repeat S9")
    record("only one suppression per file generation","return then body")


if __name__=="__main__":
    import sys
    printer,config,module=(Path(s).read_bytes() for s in sys.argv[1:])
    exercise(printer,config,module,lambda name,result:print(name,result,flush=True))
