const mod=Process.getModuleByName('libaudioclient.so');
const exp=mod.enumerateExports().filter(e=>e.name.includes('ServerProxy')&&e.name.includes('obtainBuffer')&&!e.name.includes('Static'));
const seen=new Set();let count=0;
Interceptor.attach(exp[0].address,{
 onEnter(args){this.p=args[0];this.b=args[1];this.ret=this.returnAddress;this.regs={};for(let i=19;i<25;i++)this.regs['x'+i]=this.context['x'+i].toString();},
 onLeave(result){try{if(result.toInt32()!==0||seen.has(this.p.toString()))return;
 seen.add(this.p.toString());const r={proxy:this.p.toString(),frames:this.b.readU64().toString(),frameSize:this.p.add(0x28).readU64().toString(),isOut:this.p.add(0x38).readU8(),clientInServer:this.p.add(0x39).readU8(),raw:this.b.add(8).readPointer().toString(),ret:this.ret.toString(),regs:this.regs,words:[]};
 for(let i=0;i<24;i++)r.words.push(this.p.add(i*4).readU32());r.meta=[];if(r.isOut){for(const [reg,addr] of Object.entries(this.regs)){try{const p=ptr(addr);for(let j=0;j<1024;j+=4){const rate=p.add(j).readU32(),fmt=p.add(j+4).readU32(),mask=p.add(j+8).readU32(),ch=p.add(j+12).readU32(),size=p.add(j+16).readU64().toNumber();
 if(rate<8000||rate>768000||fmt<1||fmt>6||ch<1||ch>8||size!=Number(r.frameSize))continue;
 const proxy=p.add(j+72).readPointer();r.meta.push({reg,offset:j,rate,fmt,mask,ch,size,uid:p.add(j+36).readU32(),proxy:proxy.toString(),usage:p.add(j-268).readU32(),object:addr});
 } }catch(e){}}}if(r.meta.length){const t=ptr(r.meta[0].object);r.gain=[t.add(0x574).readFloat(),t.add(0x578).readFloat(),t.add(0x57c).readFloat()];r.trackProxy=t.add(0x1f0).readPointer().toString();}r.module=Process.findModuleByAddress(this.ret)?.name;r.offset=this.ret.sub(Process.mainModule.base).toString();send(r);count++;
 }catch(e){send({error:String(e)});}}
});
send({attached:exp[0].name,address:exp[0].address.toString(),base:Process.mainModule.base.toString()});
