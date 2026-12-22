// Offline FMT:4 quality analysis. No serial access. Also used in the Node regression test.
'use strict';
globalThis.FourQuality = (() => {
  const channels = [0,1,2,3], levels = ['全件','標準','厳選'];
  const bands = [-Infinity,200,400,800,1600,3200,Infinity];
  const fired = (e,c) => !!(e.mask & (1<<c));
  const numeric = x => x !== '' && Number.isFinite(+x);
  const integer = x => /^-?\d+$/.test(x) && Number.isSafeInteger(+x);

  // Preserve console lines without PC time stamps. Never use a bare event ID across a boundary.
  function reader() {
    const result = {parts:[], missing:0, bad:0, duplicates:0, reversed:0, count:0};
    let part, last, current, reason='開始', tpl=null, boot='', key='', phase='', prev=[];
    function split(why) { part=null; current=null; prev=[]; reason=why; }
    const settings=new Map();
    function reset(why) { split(why); tpl=null; key=''; boot=''; last=null; settings.clear(); }
    function line(text) {
      const l=text.trim().replace(/^\d+\.\d+\s+/, '');
      if (!l) return;
      if (/^(### FMT:4|RESET:OK|### \(console\) joined|#DISCONNECT|### .*disconnect)/i.test(l)) {
        reset('再接続 / RESET'); return;
      }
      if (l.startsWith('#PHASE ')) { phase=l.split(/\s+/)[1]; split('測定区間'); return; }
      if (/^(CFG4,|MEAS4,|RAWCFG4,)/.test(l)) {
        const name=l.split(',').slice(0,l.startsWith('CFG4,')?2:1).join(',');
        if(settings.get(name)!==l) split('設定変更');
        settings.set(name,l); return;
      }
      if (/^(>SET_|>RESET|### (Settings|CH\d|SEGMENT|GAP|BOUNDARY)|AUTOVTH4_(START|END))/.test(l)) {
        split('設定・状態変更'); return;
      }
      if (l.startsWith('RAW4_META,')) {
        const p=l.split(',');
        if (p.length!==28) { result.bad++; reset('META 破損'); return; }
        const k=[...p.slice(1,3),...p.slice(4,12),...p.slice(13,25),p[27]].join('|');
        // Firmware can insert META between the first event and its RAW4 line.
        if ((key && k!==key || !key) && current && !current.raw && part.events.length>1) {
          part.events.pop();
          split('META 更新');
          current=last; current.dt=[null,null,null,null];
          channels.forEach(c=>{ if(fired(last,c))prev[c]=last.t+last.offset[c]; });
          part={reason,phase,events:[last]}; result.parts.push(part);
        } else if (key && k!==key && !current) split('META 更新');
        key=k; boot=p[1]+'/'+p[2]; tpl=+p[27]; return;
      }
      if (/^(RAW4X?|FIT4),/.test(l)) {
        const p=l.split(','), e=current;
        if (!e || !integer(p[1]) || +p[1]!==e.n) { result.bad++; return; }
        if (p[0]==='FIT4') {
          if (e.fit || p.length!==10 || !p.slice(2).every(numeric)) {
            result.bad++; e.fit=-1;
          } else e.fit=1;
          return;
        }
        if (e.raw || e.skip) { result.bad++; e.raw=null; e.skip='重複'; return; }
        if (p[0]==='RAW4X' && p.length===3 && /^[QHW]$/.test(p[2])) { e.skip=p[2]; return; }
        if (p.length!==111 || !/^[0-9a-f]+$/i.test(p[2]) || !p.slice(3).every(integer)
            || (boot && boot!==p[2]+'/'+p[3]) || +p[5]!==e.t || +p[7]!==e.mask
            || +p[6]!==48000 || +p[13]!==12 || +p[14]!==11
            || p.slice(15).some(x=>+x<0 || +x>4095)
            || channels.some(c=>fired(e,c) ? +p[8+c]===99 : +p[8+c]!==99)) {
          result.bad++; e.skip='破損・不一致'; return;
        }
        boot=p[2]+'/'+p[3];
        e.raw={rd:p.slice(8,12).map(Number), w:Uint16Array.from(p.slice(15)), tpl};
        return;
      }
      if (!/^\d/.test(l)) return;
      const p=l.split(/\s+/);
      if (p.length!==26 || !p.every(numeric) || !p.slice(13).every(integer) || !integer(p[0])
          || !integer(p[1]) || +p[13]<1 || +p[13]>15 || p.slice(18,22).some(x=>+x<0 || +x>15)) {
        result.bad++; split('イベント行破損'); return;
      }
      const n=+p[0], t=+p[1];
      if (last && n===last.n && t===last.t) { result.duplicates++; split('重複'); return; }
      // Adjacent, correctly numbered events may be out of time order by ~0.1 ms
      // when ADC read anchors change. Flag those, don't infer a new boot.
      if (last && (n<=last.n || t<last.t-1000)) reset('番号・時刻の巻き戻り');
      if (last && t<last.t) result.reversed++;
      if (last && n>last.n+1) { result.missing+=n-last.n-1; split('欠番後'); }
      if (!part) { part={reason,phase,events:[]}; result.parts.push(part); }
      const e={n,t,mask:+p[13],h:p.slice(14,18).map(Number),f:p.slice(18,22).map(Number),
        offset:p.slice(22,26).map(Number),dt:[null,null,null,null],fit:0,raw:null,skip:''};
      e.test=e.f.some(f=>f&8);
      for(const c of channels) if(fired(e,c)) {
        const x=t+e.offset[c];
        if(prev[c]!=null && x>=prev[c]) e.dt[c]=x-prev[c];
        prev[c]=x;
      }
      part.events.push(e); result.count++; current=last=e;
    }
    return {line,result};
  }

  // fitPulse in fourch.ino, local fit in double precision. Does not replace saved FIT4.
  function residual(c, y, peak, baseline) {
    let best=0, amplitude, shift;
    const template=globalThis.fourchTemplates.rows[c];
    for(let t=-60;t<=60;t++) {
      let xy=0, xx=0;
      for(let k=-3;k<=5;k++) {
        const v=template[204+k*48-t];
        xy+=(y[peak+k]-baseline)*v; xx+=v*v;
      }
      if(xy>0 && xy*xy/xx>best) { best=xy*xy/xx; amplitude=xy/xx; shift=t; }
    }
    if(!best) return null;
    let sum=0;
    for(let k=-3;k<=5;k++) sum+=(y[peak+k]-baseline-amplitude*template[204+k*48-shift])**2;
    return {rms:Math.sqrt(sum/9), edge:Math.abs(shift)===60, amplitude};
  }
  function metrics(e,c) {
    const q={base:null,noise:null,slope:null,rms:null,edge:null,amplitude:null,sat:!!(e.f[c]&2),state:''};
    if (!fired(e,c)) { q.state='未発火'; return q; }
    if (!e.raw) { q.state=({Q:'キュー満杯',H:'受信遅延',W:'窓不足'})[e.skip] || e.skip || '波形なし'; return q; }
    const g=12+e.raw.rd[c], y=Array.from({length:24},(_,j)=>e.raw.w[j*4+c]);
    if(g<11 || g+3>=24) { q.state='窓不足'; return q; }
    const b=y.slice(g-11,g-1);
    q.base=b.reduce((a,v)=>a+v,0)/10;
    q.noise=Math.sqrt(b.reduce((a,v)=>a+(v-q.base)**2,0)/10);
    q.slope=b.reduce((a,v,i)=>a+(i-4.5)*v,0)/82.5;
    let peak=g-1;
    for(let j=g;j<=g+3;j++) if(y[j]>y[peak])peak=j;
    const h=y[peak]-q.base;
    if (Math.sign(h)*Math.round(Math.abs(h)+1e-8)!==e.h[c]) { q.state='H 不一致'; return q; }
    if (peak+5>=24) { q.state='窓不足'; return q; }
    q.sat ||= y.slice(peak-3,peak+6).some(v=>v>=4080);
    if(q.sat) { q.state='飽和疑い'; return q; }
    if(e.raw.tpl!==globalThis.fourchTemplates.sum) { q.state='テンプレート未確認'; return q; }
    const fit=residual(c,y,peak,q.base);
    if(fit) Object.assign(q,fit); else q.state='適合不能';
    return q;
  }
  const rule='標準はフラグのビット 1（重なり）と 2（飽和）を除外。厳選はさらに波形必須、飽和疑い・探索端を除外し、基線σと残差 RMS がそれぞれ H の 10% 以下、基線傾きの絶対値が H の 2%/周回以下。';
  function assess(e,c) {
    if(e.raw?.cache?.[c]) return e.raw.cache[c];
    const q=metrics(e,c), f=e.f[c], h=e.h[c], reasons=[];
    if (f&1) reasons.push('重なり');
    if (f&2) reasons.push('飽和');
    const standard=fired(e,c) && !(f&3);
    if(q.state) reasons.push(q.state);
    if(q.edge) reasons.push('探索端');
    if(q.rms!=null) {
      if(h<=0 || q.noise>h*0.1) reasons.push('基線変動');
      if(Math.abs(q.slope)>h*0.02) reasons.push('基線の傾き');
      if(q.rms>h*0.1) reasons.push('残差大');
    }
    Object.assign(q,{standard,strict:standard && !reasons.length, reasons:reasons.join('・') || '条件内'});
    if(e.raw) { e.raw.cache ||= []; e.raw.cache[c]=q; }
    return q;
  }
  function summary(events,test) {
    const groups=channels.map(()=>levels.map(()=>({n:0,coin:0,fitWindows:0,hist:new Map(),band:Array(bands.length-1).fill(0)})));
    for(const e of events) {
      if (e.test!==test) continue;
      const active=channels.filter(c=>fired(e,c));
      const qual=active.map(c=>assess(e,c));
      active.forEach((c,i)=>{if(qual[i].rms!=null)groups[c][0].fitWindows++;});
      for(let level=0;level<3;level++) {
        const ok=qual.map(q=>[true,q.standard,q.strict][level]);
        const coin=active.length>1 && ok.every(Boolean);
        active.forEach((c,i)=>{
          if(!ok[i])return;
          const r=groups[c][level], h=e.h[c];
          r.n++; if(coin)r.coin++;
          r.hist.set(h,(r.hist.get(h)||0)+1);
          r.band[bands.findIndex(v=>v>h)-1]++;
        });
      }
    }
    for(const r of groups.flat()) {
      const sorted=[...r.hist].sort((a,b)=>a[0]-b[0]);
      function quantile(p) {
        const pos=(r.n-1)*p;
        let total=0,lo=null;
        for(const [h,n] of sorted) {
          total+=n;
          if(total>Math.floor(pos) && lo==null)lo=h;
          if(total>Math.ceil(pos))return lo+(h-lo)*(pos%1);
        }
        return null;
      }
      r.median=quantile(.5); r.width=r.n ? +((quantile(.84)-quantile(.16))/2).toFixed(6) : null;
    }
    return groups;
  }
  function ranges(events,valid) {
    const spans=[];
    let prev=false;
    for(const e of events) {
      if(valid(e)) {
        if(!prev || spans.at(-1)[1]!==e.n-1) spans.push([e.n,e.n]);
        else spans.at(-1)[1]=e.n;
        prev=true;
      } else prev=false;
    }
    return spans.map(([x,y])=>x===y?String(x):x+'–'+y);
  }
  // Common schema for the browser and the reproducible report.
  function* csvRows(events,test,partId,groups,detail) {
    const lead=[partId,events[0].n,events.at(-1).n,test?'TEST':'normal'];
    const head=['part','first','last','window'];
    if(detail) {
      yield [...head,'event','time_us','ch','mask','H','flags','FIT4','RAW4','previous_us','baseline','sigma','slope_per_round','rms','edge','standard','strict','reason'];
      for(const e of events) if(e.test===test) for(const c of channels) {
        const q=assess(e,c);
        yield [...lead,e.n,e.t,c+1,e.mask,e.h[c],e.f[c],e.fit,Number(!!e.raw),e.dt[c],q.base,q.noise,q.slope,q.rms,q.edge,q.standard,q.strict,q.reasons];
      }
      return;
    }
    yield [...head,'channel','cut','retained','total','median_H','half_P84_P16','coin_kept','coin_total',
      ...['lt200','200_399','400_799','800_1599','1600_3199','ge3200'].flatMap(k=>[k,k+'_total']),'pc_fit_available','status','criteria'];
    for(const c of channels) for(let i=0;i<3;i++) {
      const r=groups[c][i], all=groups[c][0];
      const state=!all.n?'no_trigger':i===2 && !all.fitWindows?'not_evaluable':'counts';
      yield [...lead,c+1,levels[i],r.n,all.n,r.median,r.width,r.coin,all.coin,...r.band.flatMap((v,b)=>[v,all.band[b]]),all.fitWindows,state,rule];
    }
  }
  return {reader,channels,levels,bands,assess,fired,summary,ranges,rule,csvRows};
})();
