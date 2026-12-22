'use strict';
(() => {
  const Q=globalThis.FourQuality, $=id=>document.getElementById(id);
  const fmt=x=>x==null?'—':Number(x.toFixed(2)).toLocaleString('ja-JP');
  let data, events, selected, groups, test, level=0, idx=0;
  $('rules').textContent=Q.rule;
  function addRow(id,cells) {
    const row=$(id).insertRow();
    for(const v of cells) row.insertCell().textContent=v;
  }
  function svg(values, width, height, ticks, marker=null, baseline=null) {
    const left=52, right=width-22, top=15, bottom=height-30;
    const lo=marker===null?0:Math.max(0,Math.min(...values)-10);
    const hi=Math.max(lo+1,Math.max(...values)+(marker===null?0:10));
    const x=i=>left+(right-left)*i/(values.length-1), y=v=>bottom-(bottom-top)*(v-lo)/(hi-lo);
    // Only numeric measurements and static axis labels are interpolated here.
    const path=values.map((v,i)=>(i?'L':'M')+x(i).toFixed(1)+' '+y(v).toFixed(1)).join(' ');
    const grid=[lo,(lo+hi)/2,hi].map(v=>'<path stroke="#ddd8cf" d="M'+left+' '+y(v)+'H'+right+'"/><text text-anchor="end" x="45" y="'+(y(v)+4)+'">'+fmt(v)+'</text>').join('');
    const labels=ticks.map(([i,txt])=>'<text text-anchor="middle" x="'+x(i)+'" y="'+(height-8)+'">'+txt+'</text>').join('');
    const mark=marker!=null && marker>=0 && marker<values.length ? '<path stroke="#c8654e" d="M'+x(marker)+' '+top+'V'+bottom+'"/>':'';
    const base=baseline==null?'':'<path stroke="#776b68" stroke-dasharray="5 4" d="M'+left+' '+y(baseline)+'H'+right+'"/>';
    return '<svg viewBox="0 0 '+width+' '+height+'" fill="currentColor" font-size="13">'+grid+labels+mark+base+
      '<path stroke="#216b7c" stroke-width="2" fill="none" d="'+path+'"/>'+
      (marker!==null?values.map((v,i)=>'<circle r="2.6" fill="#216b7c" cx="'+x(i)+'" cy="'+y(v)+'"/>').join(''):'')+'</svg>';
  }
  function plot() {
    Array.from($('levels').children).forEach((b,i)=>b.setAttribute('aria-pressed',String(i===level)));
    const ch=$('ch').selectedIndex, r=groups[ch][level], all=groups[ch][0], bins=Array(128).fill(0);
    Array.from($('summary').rows).forEach((tr,i)=>tr.classList.toggle('active',i===ch*3+level));
    const rates=all.band.map((n,i)=>n ? 100*r.band[i]/n : null).filter(x=>x!=null);
    $('warning').textContent=level===2 && !all.fitWindows ? 'この CH では再フィットできる波形がありません。' :
      level && rates.length ? '波高帯ごとの採用率は '+fmt(Math.min(...rates))+'〜'+fmt(Math.max(...rates))+'% です。分布の偏りと各帯の母数を確認してください。' : '';
    let outside=0;
    for(const [h,n] of r.hist) {
      if(h<0 || h>=4096) outside+=n; else bins[Math.floor(h/32)]+=n;
    }
    $('n').textContent=fmt(r.n)+' 件　横軸 H（32 刻み）・縦軸 件数'+(outside?'　範囲外 '+outside+' 件':'');
    $('hist').innerHTML=r.n?svg(bins,960,185,[0,16,32,48,64,80,96,112,127].map(i=>[i,i*32])):level===2?'厳選の該当なし。波形とテンプレートを照合できるログが必要です。':'該当なし';
  }
  function inspect(i) {
    idx=i;
    const e=selected[i];
    $('traces').replaceChildren(); $('detail').replaceChildren();
    $('prev').disabled=i<=0; $('next').disabled=i>=selected.length-1; $('event').disabled=!e;
    $('event').value=e?e.n:'';
    if(!e) { $('info').textContent='該当なし'; return; }
    $('info').textContent=fmt(e.t/1e6)+' 秒　'+(e.fit===1?'FIT4 あり':e.fit?'FIT4 不正':'FIT4 なし')+'　'+
      (e.raw?'RAW4 あり':'RAW4 なし '+e.skip);
    for(const c of Q.channels) {
      const q=Q.assess(e,c);
      addRow('detail',['CH'+(c+1),e.h[c],e.f[c],fmt(e.dt[c]),fmt(q.base),fmt(q.noise),fmt(q.slope),fmt(q.rms),q.reasons]);
      if(!e.raw)continue;
      const el=document.createElement('figure'), title=document.createElement('figcaption');
      title.textContent='CH'+(c+1)+'　+'+12*c+' µs　'+q.reasons;
      el.append(title);
      const signal=Array.from({length:24},(_,j)=>e.raw.w[4*j+c]);
      el.insertAdjacentHTML('beforeend',svg(signal,510,165,[-12,-8,-4,0,4,8,11].map(j=>[12+j,j]),12+e.raw.rd[c],q.base));
      $('traces').append(el);
    }
  }
  function refresh() {
    events=data.parts[$('part').selectedIndex].events;
    test=$('source').selectedIndex===1; selected=events.filter(e=>e.test===test);
    groups=Q.summary(events,test);
    const fits=selected.filter(e=>e.fit===1).length, raws=selected.filter(e=>e.raw).length;
    $('coverage').textContent='対象 '+fmt(selected.length)+' 件 / 区間全体 '+fmt(events.length)+' 件　FIT4 '+fmt(fits)+' 件　RAW4 '+fmt(raws)+' 件';
    $('ranges').textContent='FIT4　'+(Q.ranges(selected,e=>e.fit===1).join(', ')||'なし')+'　／　RAW4　'+(Q.ranges(selected,e=>e.raw).join(', ')||'なし');
    $('summary').replaceChildren();
    for(const c of Q.channels) groups[c].forEach((r,i)=>{
      const a=groups[c][0];
      const unknown=i===2 && a.n && !a.fitWindows;
      addRow('summary',['CH'+(c+1),Q.levels[i],r.n+' / '+a.n,unknown?'評価不能':a.n?fmt(100*r.n/a.n)+'%':'—',fmt(r.median),fmt(r.width),
        r.coin+' / '+a.coin,r.band.map((v,k)=>v+'/'+a.band[k]).join('　')]);
    });
    $('ch').selectedIndex=Math.max(0,groups.findIndex(g=>g[0].n));
    level=0; plot(); inspect(0);
  }
  function download(detail) {
    const chunks=['\uFEFF'];
    let block='';
    for(const row of Q.csvRows(events,test,$('part').selectedIndex+1,groups,detail)) {
      block+=row.join(',')+'\r\n';
      if(block.length>1000000) { chunks.push(new Blob([block])); block=''; }
    }
    const a=document.createElement('a');
    a.href=URL.createObjectURL(new Blob([...chunks,block],{type:'text/csv;charset=utf-8'}));
    a.download='quality-'+events[0].n+'-'+(test?'test':'normal')+(detail?'-events':'')+'.csv';
    a.click(); setTimeout(()=>URL.revokeObjectURL(a.href),30000);
  }
  $('file').onchange=async e=>{
    const file=e.target.files[0]; if(!file)return;
    $('report').hidden=true; $('file').disabled=true; $('status').textContent='読み込み中…';
    data=events=selected=groups=null;
    try {
      const p=Q.reader(), stream=file.stream().pipeThrough(new TextDecoderStream()).getReader();
      let rest='';
      while(true) {
        const {value,done}=await stream.read(); if(done)break;
        const lines=(rest+value).split('\n'); rest=lines.pop(); lines.forEach(p.line);
      }
      p.line(rest); data=p.result;
      if(!data.count)throw Error('FMT:4 イベントがありません。保存したログを選んでください。');
      $('status').className=(data.bad||data.missing||data.duplicates)?'warn':'';
      $('status').textContent=fmt(data.count)+' 件　欠番 '+data.missing+' 件　破損・不一致 '+data.bad+' 行　重複 '+data.duplicates+' 件　時刻逆転 '+data.reversed+' 件';
      $('part').replaceChildren();
      let max=0;
      data.parts.forEach(({events:v,reason,phase},i)=>{
        $('part').add(new Option((i+1)+'　#'+v[0].n+'–'+v.at(-1).n+'　'+v.length+' 件　'+phase+' '+reason,i));
        if(v.length>data.parts[max].events.length)max=i;
      });
      $('part').selectedIndex=max;
      $('source').selectedIndex=data.parts[max].events.every(e=>e.test)?1:0;
      refresh(); $('report').hidden=false;
    } catch(err) { $('status').className='warn'; $('status').textContent=err.message; }
    finally { $('file').disabled=false; }
  };
  Q.levels.forEach((name,i)=>{
    const b=document.createElement('button'); b.textContent=name; b.onclick=()=>{level=i;plot();}; $('levels').append(b);
  });
  $('part').onchange=$('source').onchange=refresh;
  $('ch').onchange=plot; $('prev').onclick=()=>inspect(idx-1); $('next').onclick=()=>inspect(idx+1);
  $('event').onchange=()=>{
    const target=+$('event').value, i=selected.findIndex(e=>e.n===target);
    if(i>=0) inspect(i); else {inspect(idx); $('info').textContent='この区間・対象には指定の番号がありません';}
  };
  $('csv').onclick=()=>download(false); $('rows').onclick=()=>download(true);
})();
