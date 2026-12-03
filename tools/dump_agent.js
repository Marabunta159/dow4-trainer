const ga = Process.getModuleByName('GameAssembly.dll');
const base = ga.base;
function f(name, ret, args){ return new NativeFunction(ga.getExportByName(name), ret, args); }
const A = {
 domain_get: f('il2cpp_domain_get','pointer',[]),
 thread_attach: f('il2cpp_thread_attach','pointer',['pointer']),
 domain_get_assemblies: f('il2cpp_domain_get_assemblies','pointer',['pointer','pointer']),
 assembly_get_image: f('il2cpp_assembly_get_image','pointer',['pointer']),
 image_get_name: f('il2cpp_image_get_name','pointer',['pointer']),
 image_get_class_count: f('il2cpp_image_get_class_count','size_t',['pointer']),
 image_get_class: f('il2cpp_image_get_class','pointer',['pointer','size_t']),
 class_get_name: f('il2cpp_class_get_name','pointer',['pointer']),
 class_get_namespace: f('il2cpp_class_get_namespace','pointer',['pointer']),
 class_get_parent: f('il2cpp_class_get_parent','pointer',['pointer']),
 class_get_declaring_type: f('il2cpp_class_get_declaring_type','pointer',['pointer']),
 class_get_fields: f('il2cpp_class_get_fields','pointer',['pointer','pointer']),
 class_get_methods: f('il2cpp_class_get_methods','pointer',['pointer','pointer']),
 field_get_name: f('il2cpp_field_get_name','pointer',['pointer']),
 field_get_offset: f('il2cpp_field_get_offset','size_t',['pointer']),
 field_get_type: f('il2cpp_field_get_type','pointer',['pointer']),
 field_get_flags: f('il2cpp_field_get_flags','int',['pointer']),
 type_get_name: f('il2cpp_type_get_name','pointer',['pointer']),
 method_get_name: f('il2cpp_method_get_name','pointer',['pointer']),
 method_get_param_count: f('il2cpp_method_get_param_count','int',['pointer']),
 method_get_param: f('il2cpp_method_get_param','pointer',['pointer','int']),
 method_get_return_type: f('il2cpp_method_get_return_type','pointer',['pointer']),
 method_get_flags: f('il2cpp_method_get_flags','int',['pointer','pointer']),
 free: f('il2cpp_free','void',['pointer']),
 field_static_get_value: f('il2cpp_field_static_get_value','void',['pointer','pointer']),
};
const s = p => p.isNull() ? '' : p.readUtf8String();
function tn(t){ const p=A.type_get_name(t); const r=s(p); A.free(p); return r; }
function cname(k){ if(k.isNull()) return ''; const d=A.class_get_declaring_type(k); const ns=s(A.class_get_namespace(k)); let n=s(A.class_get_name(k)); if(!d.isNull()) return cname(d)+'/'+n; return ns?ns+'.'+n:n; }
rpc.exports = {
 assemblies(){ const dom=A.domain_get(); A.thread_attach(dom); const cnt=Memory.alloc(8); const arr=A.domain_get_assemblies(dom,cnt); const n=cnt.readU64().toNumber(); const out=[]; for(let i=0;i<n;i++){ const img=A.assembly_get_image(arr.add(i*8).readPointer()); out.push([s(A.image_get_name(img)), A.image_get_class_count(img).toNumber()]); } return out; },
 dump(imgName){ const dom=A.domain_get(); A.thread_attach(dom); const cnt=Memory.alloc(8); const arr=A.domain_get_assemblies(dom,cnt); const n=cnt.readU64().toNumber(); let img=null; for(let i=0;i<n;i++){ const im=A.assembly_get_image(arr.add(i*8).readPointer()); if(s(A.image_get_name(im))===imgName) img=im; } if(!img) return 'NOIMG';
  const lines=[]; const cc=A.image_get_class_count(img).toNumber();
  for(let c=0;c<cc;c++){ const k=A.image_get_class(img,c); const par=A.class_get_parent(k);
   lines.push('class '+cname(k)+(par.isNull()?'':' : '+cname(par)));
   const it=Memory.alloc(8); it.writePointer(NULL); let fd;
   while(!(fd=A.class_get_fields(k,it)).isNull()){ const fl=A.field_get_flags(fd); lines.push('  F '+((fl&0x10)?'static ':'')+((fl&0x40)?'const ':'')+tn(A.field_get_type(fd))+' '+s(A.field_get_name(fd))+' @0x'+A.field_get_offset(fd).toString(16)+(((fl&0x40)&&(fl&0x10))?(()=>{const b=Memory.alloc(16);b.writeU64(0);try{A.field_static_get_value(fd,b);}catch(e){} return ' = '+b.readS32();})():'')); }
   const it2=Memory.alloc(8); it2.writePointer(NULL); let m;
   while(!(m=A.class_get_methods(k,it2)).isNull()){ const pc=A.method_get_param_count(m); const ps=[]; for(let j=0;j<pc;j++) ps.push(tn(A.method_get_param(m,j))); const mp=m.readPointer(); const fl=A.method_get_flags(m,NULL);
    lines.push('  M '+((fl&0x10)?'static ':'')+tn(A.method_get_return_type(m))+' '+s(A.method_get_name(m))+'('+ps.join(', ')+')'+(mp.isNull()?'':' rva=0x'+mp.sub(base).toString(16))); }
  }
  return lines.join('\n'); }
};
