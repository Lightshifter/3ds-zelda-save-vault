#!/usr/bin/env python3
import struct, hashlib, wave
from pathlib import Path

root=Path(__file__).resolve().parent
p=root/"Zelda-Save-Vault.cia"
b=p.read_bytes()
def align(n): return (n+63)&~63
def u32(o): return struct.unpack_from("<I",b,o)[0]
def sha(x): return hashlib.sha256(x).digest()

header,typ,ver,cert,ticket,tmd,meta,content=struct.unpack_from("<IHHIIIIQ",b,0)
assert header==0x2020 and typ==0 and ver==0
cert_o=align(header)
ticket_o=align(cert_o+cert)
tmd_o=align(ticket_o+ticket)
content_o=align(tmd_o+tmd)
assert content_o+content<=len(b)
assert b[0x20]&0x80

def signed_body(o):
    sig=struct.unpack_from(">I",b,o)[0]
    sizes={0x10000:0x200,0x10001:0x100,0x10002:0x3C,0x10003:0x200,0x10004:0x100,0x10005:0x3C}
    return o+align(4+sizes[sig])

tb=signed_body(tmd_o)
tid=struct.unpack_from(">Q",b,tb+0x4c)[0]
expected=0x000400000F3B7400
assert tid==expected,hex(tid)
ticket_tid=struct.unpack_from(">Q",b,signed_body(ticket_o)+0x9c)[0]
assert ticket_tid==tid

info=tb+0xC4
records=info+64*0x24
assert sha(b[info:records])==b[tb+0xA4:tb+0xC4]
count=struct.unpack_from(">H",b,tb+0x9E)[0]
assert count==1
cid,index,ctype,csize=struct.unpack_from(">IHHQ",b,records)
assert csize==content
ncch=content_o
c=b[ncch:ncch+csize]
assert sha(c)==b[records+16:records+48]
assert c[0x100:0x104]==b"NCCH"
program=struct.unpack_from("<Q",c,0x118)[0]
assert program==tid
product=c[0x150:0x160].split(b"\0")[0].decode()
assert product=="CTR-P-ZSVT"
assert c[0x18F]&4, "NCCH should be unencrypted"

ex_size=struct.unpack_from("<I",c,0x180)[0]
ex=c[0x200:0xA00]
assert ex_size==0x400
assert sha(ex[:0x400])==c[0x160:0x180]
def services(off):
    return [ex[off+i*8:off+(i+1)*8].split(b"\0")[0].decode("ascii")
            for i in range(34) if ex[off+i*8:off+(i+1)*8].strip(b"\0")]
aci=services(0x250)
desc=services(0x650)
expected_services={"apt:u","APT:U","gsp::Gpu","hid:USER","fs:USER","cfg:u","dsp::DSP","mcu::HWC","ptm:u"}
assert set(aci)==expected_services,aci
assert set(desc)==expected_services,desc

exe_off,exe_size=struct.unpack_from("<II",c,0x1A0)
exe=c[exe_off*512:(exe_off+exe_size)*512]
assert sha(exe[:512])==c[0x1C0:0x1E0]
files={}
for i in range(10):
    name,off,size=struct.unpack_from("<8sII",exe,i*16)
    name=name.rstrip(b"\0").decode()
    if name:
        data=exe[512+off:512+off+size]
        assert len(data)==size
        assert sha(data)==exe[512-(i+1)*32:512-i*32]
        files[name]=data
assert {" .code".strip(),"icon","banner"}<=files.keys()
assert files["icon"]==(root/"icon.icn").read_bytes()
assert files["banner"]==(root/"banner.bnr").read_bytes()
assert files["icon"][:4]==b"SMDH"
assert files["banner"][:4]==b"CBMD"
assert (root/"Zelda-Save-Vault.3dsx").read_bytes()[:4]==b"3DSX"
with wave.open(str(root/"audio.wav")) as w:
    assert w.getsampwidth()==2 and w.getnframes()/w.getframerate()<3

print(f"CIA: {p}")
print(f"Size: {len(b)} bytes")
print(f"SHA256: {hashlib.sha256(b).hexdigest()}")
print(f"Title ID: {tid:016X}")
print(f"Product code: {product}")
print("ExHeader services:",", ".join(aci))
print("Access descriptor services:",", ".join(desc))
print("Verified CIA, ticket, TMD, NCCH, ExHeader, icon and banner hashes.")
