// ---- IL2CPP runtime resolver (name based, version tolerant) ----
const GA = Process.getModuleByName('GameAssembly.dll');
function nf(n,r,a){ return new NativeFunction(GA.getExportByName(n), r, a); }
const IL = {
 domain_get: nf('il2cpp_domain_get','pointer',[]),
 thread_attach: nf('il2cpp_thread_attach','pointer',['pointer']),
 domain_get_assemblies: nf('il2cpp_domain_get_assemblies','pointer',['pointer','pointer']),
 assembly_get_image: nf('il2cpp_assembly_get_image','pointer',['pointer']),
 image_get_name: nf('il2cpp_image_get_name','pointer',['pointer']),
 class_from_name: nf('il2cpp_class_from_name','pointer',['pointer','pointer','pointer']),
 class_get_method_from_name: nf('il2cpp_class_get_method_from_name','pointer',['pointer','pointer','int']),
 class_get_field_from_name: nf('il2cpp_class_get_field_from_name','pointer',['pointer','pointer']),
 field_get_offset: nf('il2cpp_field_get_offset','size_t',['pointer']),
 class_get_nested_types: nf('il2cpp_class_get_nested_types','pointer',['pointer','pointer']),
 class_get_name: nf('il2cpp_class_get_name','pointer',['pointer']),
 class_get_static_field_data: nf('il2cpp_class_get_static_field_data','pointer',['pointer']),
};
const _images = {};
function image(asm){ if(_images[asm]) return _images[asm]; const dom=IL.domain_get(); IL.thread_attach(dom); const c=Memory.alloc(8); const arr=IL.domain_get_assemblies(dom,c); const n=c.readU64().toNumber(); for(let i=0;i<n;i++){ const im=IL.assembly_get_image(arr.add(i*8).readPointer()); _images[im.isNull()?'':IL.image_get_name(im).readUtf8String()]=im; } if(!_images[asm]) throw new Error('assembly not found: '+asm); return _images[asm]; }
function klass(asm, full){ const parts=full.split('/'); const i=parts[0].lastIndexOf('.'); const ns=Memory.allocUtf8String(i<0?'':parts[0].slice(0,i)), nm=Memory.allocUtf8String(i<0?parts[0]:parts[0].slice(i+1));
  let k=NULL; try { k=IL.class_from_name(image(asm), ns, nm); } catch(e) {}
  if(k.isNull()){ for(const n in _images){ const im=_images[n]; if(im.isNull()) continue; k=IL.class_from_name(im, ns, nm); if(!k.isNull()) break; } }
  if(k.isNull()) throw new Error('class not found: '+full);
  for(const sub of parts.slice(1)){ const it=Memory.alloc(8); it.writePointer(NULL); let t, f=NULL; while(!(t=IL.class_get_nested_types(k,it)).isNull()){ if(IL.class_get_name(t).readUtf8String()===sub){ f=t; break; } } if(f.isNull()) throw new Error('nested not found: '+sub); k=f; } return k; }
function method(k, name, argc){ const m=IL.class_get_method_from_name(k, Memory.allocUtf8String(name), argc); if(m.isNull()) throw new Error('method not found: '+name+'/'+argc); return { mi:m, ptr:m.readPointer() }; }
function field(k, name){ const f=IL.class_get_field_from_name(k, Memory.allocUtf8String(name)); if(f.isNull()) throw new Error('field not found: '+name); return IL.field_get_offset(f).toNumber(); }
function fn(m, ret, args){ const f=new NativeFunction(m.ptr, ret, args.concat(['pointer'])); return (...a)=>f(...a, m.mi); }
