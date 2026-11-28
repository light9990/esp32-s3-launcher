#pragma once
#include <pgmspace.h>
static const char CARD_JS[] PROGMEM = R"SDJS(
'use strict';
(() => {
  const el = id => document.getElementById(id);
  const model = {path:'/', trash:false, entries:[], selected:new Set(), clip:null, installing:null, locked:false, ready:false};
  const itemPath=(dir,name)=>dir==='/'?'/'+name:dir+'/'+name;
  const dirname=path=>path.slice(0,path.lastIndexOf('/'))||'/';
  const basename=path=>path.slice(path.lastIndexOf('/')+1);
  const units=['بایت','KiB','MiB','GiB'];
  function sizeOf(n) {
    let i=0;
    while(n>=1024 && i<units.length-1){n/=1024;i++;}
    return n.toLocaleString('fa-IR',{maximumFractionDigits:i?1:0})+' '+units[i];
  }
  function status(message,bad=false) {
    el('sdStatus').textContent=message;
    el('sdStatus').classList.toggle('bad',bad);
  }
  function failure(message,code) {return Object.assign(new Error(message),{code});}
  async function request(route,fields,query) {
    if(fields!==undefined && !token) await refresh();
    const options={cache:'no-store'};
    if(fields!==undefined) {
      options.method='POST';
      options.headers={'X-CSRF-Token':token};
      options.body=fields instanceof FormData?fields:new URLSearchParams(fields);
    }
    const url='/api/sd/'+route+(query?'?'+new URLSearchParams(query):'');
    const resp=await fetch(url,options);
    let data;
    try {data=await resp.json();}
    catch {throw failure('پاسخ کارت کامل نرسید. دوباره فهرست را باز کن.',resp.status);}
    if(!resp.ok || data.ok===false) throw failure(data.message||'درخواست انجام نشد.',resp.status);
    return data;
  }
  async function waitJob(job) {
    const id=job.id;
    while(job.running) {
      await new Promise(resolve=>setTimeout(resolve,400));
      job=await request('job');
      if(job.id!==id) throw Error('عملیات دیگری آغاز شده است. وضعیت فایل‌ها را تازه کن.');
    }
    if(job.code!==200) throw failure(job.message||'عملیات کارت کامل نشد.',job.code);
  }
  function controls() {
    el('sdControls').disabled=model.locked||!model.ready;
    for(const id of ['sdRefresh','sdReconnect','sdTrash']) el(id).disabled=model.locked;
    const chosen=model.selected.size;
    for(const id of ['sdCopy','sdCut','sdRecycle','sdRestore']) el(id).disabled=!chosen;
    el('sdPaste').disabled=!model.clip;
    el('sdUp').disabled=model.trash||model.path==='/';
    el('sdCount').textContent=chosen?chosen.toLocaleString('fa-IR')+' مورد انتخاب شده':'';
    el('sdClip').textContent=model.clip?(model.clip.move?'برای جابه‌جایی':'برای کپی')+' • '+model.clip.items.length.toLocaleString('fa-IR')+' مورد':'';
  }
  async function perform(label,fn) {
    if(model.locked) return;
    model.locked=true;controls();status(label);
    try {
      const result=await fn();
      status(result||'');
    } catch(e) {
      status(e.message,true);
    } finally {model.locked=false;controls();}
  }
  function visibleEntries(){
    const query=el('sdQuery').value.trim().toLocaleLowerCase();
    const order=el('sdOrder').value;
    return model.entries.filter(e=>e.name.toLocaleLowerCase().includes(query)).sort((a,b)=>{
      if(a.dir!==b.dir) return a.dir?-1:1;
      const bySize=order==='large'?b.size-a.size:order==='small'?a.size-b.size:0;
      return bySize||a.name.localeCompare(b.name,'fa',{numeric:true});
    });
  }
  function key(e){return model.trash?e.id:e.name;}
  function button(label,callback) {
    const b=document.createElement('button');b.textContent=label;b.onclick=callback;return b;
  }
  function show(id,yes) {el(id).classList.toggle('hidden',!yes);}
  function draw() {
    const trash=model.trash;
    el('sdTrash').textContent=trash?'بازگشت به فایل‌ها':'سطل زباله';
    el('sdPath').textContent=trash?'سطل زباله':model.path;
    for(const id of ['sdNormal','sdCopy','sdCut','sdPaste','sdRecycle','sdUp']) show(id,!trash);
    for(const id of ['sdRestore','sdEmpty']) show(id,trash);
    const list=el('sdRows');list.replaceChildren();
    const entries=visibleEntries();
    for(const item of entries) {
      const row=document.createElement('div');row.className='fileline';
      const name=document.createElement('div');name.className='sdname';
      const ck=document.createElement('input');ck.type='checkbox';ck.checked=model.selected.has(key(item));
      ck.setAttribute('aria-label','انتخاب '+item.name);
      ck.onchange=()=>{if(ck.checked)model.selected.add(key(item));else model.selected.delete(key(item));controls();};
      name.append(ck);
      const display=trash?basename(item.name):item.name;
      const text=document.createElement('bdi');text.dir='auto';text.textContent=display;
      if(item.dir && !trash) {const b=button('',()=>navigate(itemPath(model.path,item.name),false));b.append(text);name.append(b);}
      else name.append(text);
      const info=document.createElement('small');info.textContent=(item.dir?'پوشه':sizeOf(item.size))+(trash?' • '+dirname(item.name):'');
      name.append(info);row.append(name);
      const actions=document.createElement('div');actions.className='sdacts';
      if(trash) {
        actions.append(button('بازیابی',()=>restoreItems([item])));
      } else {
        const path=itemPath(model.path,item.name);
        if(!item.dir) {
          const a=document.createElement('a');a.className='button';a.textContent='دانلود';a.download=item.name;
          a.href='/api/sd/download?'+new URLSearchParams({path});
          a.onclick=event=>{if(model.locked)event.preventDefault();};actions.append(a);
          if(/\.bin$/i.test(item.name) && item.size>0 && item.size<=5242880) actions.append(button('نصب در جایگاه',()=>pickSlot(path)));
        }
        actions.append(button('تغییر نام',()=>renameItem(item)));
      }
      row.append(actions);list.append(row);
    }
    if(!entries.length) list.textContent=el('sdQuery').value?'موردی پیدا نشد.':trash?'سطل زباله خالی است.':'این پوشه خالی است.';
    controls();
  }
  async function loadView(path=model.path,trash=model.trash) {
    const data=trash?await request('trash'):await request('list',undefined,{path});
    model.path=path;model.trash=trash;model.entries=data.items;model.selected.clear();model.ready=true;
    el('sdSpace').textContent='فضای آزاد '+sizeOf(data.free)+' از '+sizeOf(data.total);
    show('sdInstallBox',false);model.installing=null;draw();
  }
  function clearCardView() {
    model.ready=false;model.entries=[];model.selected.clear();model.clip=null;model.installing=null;
    el('sdSpace').textContent='';el('sdRows').replaceChildren();show('sdInstallBox',false);controls();
  }
  function navigate(path,trash) {
    return perform('در حال خواندن کارت…',async()=>{
      el('sdQuery').value='';await loadView(path,trash);
    });
  }
  window.openCard=()=>perform('در حال خواندن کارت…',async()=>{
    const j=await request('job');
    if(j.running) {status('عملیات قبلی روی برد در جریان است…');await waitJob(j);}
    try {await loadView();}
    catch(e) {
      if(e.code===404 && !model.trash && model.path!=='/') {await loadView('/',false);return;}
      clearCardView();throw e;
    }
  });
  document.querySelector('[data-tab=sd]').disabled=false;
  el('sdRefresh').onclick=window.openCard;
  el('sdReconnect').onclick=()=>perform('در حال اتصال…',async()=>{
    clearCardView();
    await request('remount',{});await loadView('/',false);return 'کارت آماده است.';
  });
  el('sdUp').onclick=()=>navigate(dirname(model.path),false);
  el('sdTrash').onclick=()=>navigate(model.path,!model.trash);
  el('sdQuery').oninput=draw;el('sdOrder').onchange=draw;
  el('sdAll').onclick=()=>{
    const keys=visibleEntries().map(key), clear=keys.every(k=>model.selected.has(k));
    for(const k of keys){if(clear)model.selected.delete(k);else model.selected.add(k);}draw();
  };
  el('sdNew').onclick=()=>{
    const n=prompt('نام پوشه');if(!n)return;
    perform('در حال ساخت پوشه…',async()=>{await request('mkdir',{path:named(model.path,n)});await loadView();return 'پوشه ساخته شد.';});
  };
  function named(dir,n){
    if(!n || n==='.' || n==='..' || /[\/\\]/.test(n)) throw Error('یک نام ساده برای فایل یا پوشه وارد کن.');
    return itemPath(dir,n);
  }
  function selectClip(move) {
    model.clip={move,items:[...model.selected].map(n=>itemPath(model.path,n))};
    controls();status('پوشهٔ مقصد را باز کن و «جای‌گذاری» را بزن.');
  }
  el('sdCopy').onclick=()=>selectClip(false);el('sdCut').onclick=()=>selectClip(true);
  async function withConflict(name,fn) {
    try {await fn(false);return true;}
    catch(e) {
      if(e.code!==409) throw e;
      if(!confirm('«'+name+'» در مقصد وجود دارد. نسخهٔ فعلی به سطل منتقل و جایگزین شود؟')) return false;
      await fn(true);return true;
    }
  }
  async function batch(items,step) {
    let count=0;
    try {
      for(const i of items) if(await step(i)) count++;
    } catch(e) {
      try{await loadView();}catch{}
      throw Error(count?'انجام شد: '+count.toLocaleString('fa-IR')+' مورد. '+e.message:e.message);
    }
    await loadView();return 'انجام شد: '+count.toLocaleString('fa-IR')+' مورد.';
  }
  el('sdPaste').onclick=()=>perform('در حال جای‌گذاری…',async()=>{
    const clip=model.clip;
    return batch([...clip.items],async from=>{
      let n=basename(from);
      if(dirname(from)===model.path) {
        if(clip.move)return false;
        const newName=prompt('نام نسخهٔ کپی', 'کپی '+n);if(!newName)return false;n=newName;
      }
      const to=named(model.path,n);
      const ok=await withConflict(n,async replace=>waitJob(await request(clip.move?'move':'copy',{from,to,replace:replace?1:0})));
      if(ok && clip.move) {clip.items=clip.items.filter(p=>p!==from);if(!clip.items.length)model.clip=null;}
      return ok;
    });
  });
  function renameItem(item) {
    const n=prompt('نام جدید',item.name);if(!n || n===item.name)return;
    return perform('در حال تغییر نام…',async()=>{
      const from=itemPath(model.path,item.name),to=named(model.path,n);
      const done=await withConflict(n,async replace=>waitJob(await request('move',{from,to,replace:replace?1:0})));
      await loadView();return done?'نام تغییر کرد.':'';
    });
  }
  el('sdRecycle').onclick=()=>{
    const items=[...model.selected];
    if(!confirm(items.length.toLocaleString('fa-IR')+' مورد با محتویاتشان به سطل زباله منتقل شوند؟'))return;
    perform('در حال انتقال به سطل…',()=>batch(items,async n=>{await request('recycle',{path:itemPath(model.path,n)});return true;}));
  };
  function restoreItems(items) {
    return perform('در حال بازیابی…',()=>batch(items,async e=>{
      try{await request('restore',{id:e.id});}
      catch(x){
        if(x.code!==409)throw x;
        const n=prompt('نام اصلی اشغال است. نام دیگری برای بازیابی وارد کن.',basename(e.name));
        if(!n)return false;
        await request('restore',{id:e.id,name:n});
      }
      return true;
    }));
  }
  el('sdRestore').onclick=()=>restoreItems(model.entries.filter(e=>model.selected.has(e.id)));
  el('sdEmpty').onclick=()=>{
    if(!confirm('همهٔ موارد سطل برای همیشه پاک شوند؟ پس از این کار قابل بازیابی نیستند.'))return;
    perform('در حال خالی‌کردن سطل…',async()=>{await waitJob(await request('empty',{}));await loadView();return 'سطل خالی شد.';});
  };
  el('sdUpload').onclick=()=>el('sdInput').click();
  el('sdInput').onchange=()=>{
    const files=[...el('sdInput').files];el('sdInput').value='';
    perform('در حال آپلود…',()=>batch(files,async f=>{
      const path=named(model.path,f.name);
      let replace=false;
      if(model.entries.some(e=>e.name===f.name)){
        if(!confirm('فایل «'+f.name+'» جایگزین شود؟ نسخهٔ قبلی به سطل منتقل می‌شود.'))return false;
        replace=true;
      }
      async function send(allow) {
        status('در حال ارسال '+f.name+'…');
        const form=new FormData();form.append('file',f);
        await request('upload',form,{path,size:f.size,replace:allow?1:0});
      }
      if(replace) {await send(true);return true;}
      return withConflict(f.name,send);
    }));
  };
  function pickSlot(path){
    if(!state || !state.layoutOK || !state.storageOK) {status('جایگاه‌های لانچر آماده نیستند.',true);return;}
    model.installing={path,slots:state.slots.map(s=>({...s}))};el('sdInstallFile').textContent=path;
    const sel=el('sdSlot');sel.replaceChildren();
    for(const s of state.slots) {
      const o=document.createElement('option');o.value=s.id;
      o.textContent='جایگاه '+(s.id+1).toLocaleString('fa-IR')+' • '+(s.valid?(s.name||s.project):'خالی');sel.append(o);
    }
    const free=state.slots.find(s=>!s.valid);if(free)sel.value=free.id;
    el('sdAppName').value=basename(path).replace(/\.bin$/i,'');show('sdInstallBox',true);
    el('sdInstallBox').scrollIntoView({block:'nearest'});
  }
  el('sdCancelInstall').onclick=()=>{model.installing=null;show('sdInstallBox',false);};
  el('sdInstall').onclick=()=>{
    const choice=model.installing, path=choice&&choice.path, slot=el('sdSlot').value,name=el('sdAppName').value.trim();
    if(!path || !name || new TextEncoder().encode(name).length>64) {status('نام برنامه را بین ۱ تا ۶۴ بایت وارد کن.',true);return;}
    const current=choice.slots.find(s=>String(s.id)===slot);
    const warning=current&&current.valid?'برنامهٔ «'+(current.name||current.project)+'» در این جایگاه جایگزین می‌شود.':'';
    if(!confirm('«'+basename(path)+'» در جایگاه '+(Number(slot)+1)+' نصب شود؟ '+warning))return;
    perform('در حال نصب و بررسی فایل روی برد…',async()=>{
      try {await waitJob(await request('install',{path,slot,name,revision:current.revision,time:Math.floor(Date.now()/1000)}));}
      catch(e) {if(e.code===412){await refresh();show('sdInstallBox',false);model.installing=null;}throw e;}
      await refresh();await loadView();return 'برنامه نصب و بررسی شد. برای اجرای آن تب «برنامه‌ها» را باز کن.';
    });
  };
})();
)SDJS";
