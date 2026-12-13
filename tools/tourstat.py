#!/usr/bin/env python3
"""Per-stage summary of a Galaxy Vita tour log: shown fps (5 s windows after a 10 s settle), game thread, player cpu, back end, GPU, hitches.
feel312: a second line per stage from the "feel:" lines (port/feel_meter.h; the windows' hold histograms are added up, so the percentiles are the stage's own):
display interval median / p95 / p99 / worst, missed refreshes and their longest run, time under 55 fps, hitches and recovery; and a third from "sim-clock:" /
"sim-exact:" (the simulation's speed: mean, the worst second, the fastest window, turns ahead of / behind the display's clock, turns dropped).
A log without "tour: jumping" lines is one stage, "(whole log)". --settle S (default 12) leaves out the first S seconds of a stage."""
import re,sys,statistics as st
def ts(s):
    h,m,x=s.split(':'); return int(h)*3600+int(m)*60+float(x)
MS=16.68335
def pct(hist,permille):
    n=sum(hist.values())
    if not n: return 0
    need=(n*permille+999)//1000; seen=0
    for h in sorted(hist):
        seen+=hist[h]
        if seen>=need: return h
    return max(hist)
def new():
    return {'fps':[],'game':[],'pl':[],'be':[],'becpu':[],'hitch':0,'gpu':[],'draws':[],'rungs':[],'nat':[],'tc':[],
            'hist':{},'missed':0,'run':0,'slow':0,'fh':0,'rec':[],'recw':0,'feelt':0.0,'sim':[],'simworst':[],'ex':{'ahead':0,'owed':0,'dropped':0,'denied':0,'n':0}}
args=sys.argv[1:]; settle=12
if '--settle' in args:
    i=args.index('--settle'); settle=float(args[i+1]); del args[i:i+2]
for path in args:
    stage=None; t0=0; S={}; order=[]
    if not any('tour: jumping to' in l for l in open(path,errors='replace')):
        stage='(whole log)'; S[stage]=new(); order.append(stage); t0=-1e9
    for line in open(path,errors='replace'):
        m=re.match(r'(\d\d:\d\d:\d\d\.\d+) (.*)',line)
        if not m: continue
        t=ts(m.group(1)); body=m.group(2)
        j=re.search(r'tour: jumping to (\w+)',body)
        if j:
            stage=j.group(1); t0=t
            if stage not in S: S[stage]=new(); order.append(stage)
            continue
        if not stage: continue
        d=S[stage]
        if body.startswith('perf: 5.0 s:') and t-t0>=settle:
            f=re.search(r'shown ([\d.]+) fps',body); g=re.search(r'game thread ([\d.]+) ms/turn',body)
            p=re.search(r'player cpu ([\d.]+) ms/frame',body); b=re.search(r'back end ([\d.]+) ms/frame wall, cpu ([\d.]+), (\d+) draws',body)
            if f: d['fps'].append(float(f.group(1)))
            if g: d['game'].append(float(g.group(1)))
            if p: d['pl'].append(float(p.group(1)))
            if b: d['be'].append(float(b.group(1))); d['becpu'].append(float(b.group(2))); d['draws'].append(int(b.group(3)))
        elif body.startswith('hitch:') and t-t0>=settle: d['hitch']+=1
        elif body.startswith('turn-cost: kind=draw-selected') and t-t0>=settle:
            w=re.search(r'turns=(\d+).*?work_us=(\d+)',body)
            if w and int(w.group(1))>0: d['tc'].append(int(w.group(2))/int(w.group(1))/1000)
        elif body.startswith('feel:') and t-t0>=settle:
            f=re.search(r'feel: ([\d.]+) s in play.*missed refreshes (\d+) \(longest run (\d+)\); below [\d.]+ fps (\d+) ms; hitches (\d+), recovered (\d+) \(mean (\d+) ms, worst (\d+) ms\).*hist(.*)',body)
            if f:
                d['feelt']+=float(f.group(1)); d['missed']+=int(f.group(2)); d['run']=max(d['run'],int(f.group(3))); d['slow']+=int(f.group(4)); d['fh']+=int(f.group(5))
                d['rec']+=[int(f.group(7))]*int(f.group(6)); d['recw']=max(d['recw'],int(f.group(8)))
                for h,n in re.findall(r'(\d+):(\d+)',f.group(9)): d['hist'][int(h)]=d['hist'].get(int(h),0)+int(n)
        elif body.startswith('sim-clock:') and t-t0>=settle:
            f=re.search(r'([\d.]+)% of real time, worst second ([\d.]+)%',body)
            if f: d['sim'].append(float(f.group(1))); d['simworst'].append(float(f.group(2)))
        elif body.startswith('sim-exact:') and t-t0>=settle:
            f=re.search(r'ahead (\d+).*?owed at most (\d+).*?dropped (\d+).*?not taken (\d+)',body)
            if f:
                e=d['ex']; e['n']+=1; e['ahead']+=int(f.group(1)); e['owed']=max(e['owed'],int(f.group(2))); e['dropped']+=int(f.group(3)); e['denied']+=int(f.group(4))
        g2=re.search(r'GPU ([\d.]+) ms',body)
        if g2 and ('autoq' in body or 'gpu ' in body.lower()) and t-t0>=settle: d['gpu'].append(float(g2.group(1)))
        r=re.search(r'(even 30|plain 60|60 Assist|cheaper background|edge smoothing off|896x512|848)',body)
        if r and ('rung' in body or 'even60:' in body or 'ladder' in body) and t-t0>=1: d['rungs'].append(r.group(1))
    print(f'== {path}')
    for s in order:
        d=S[s]; f=d['fps']
        mean=lambda v:(sum(v)/len(v)) if v else 0
        print(f"{s:24s} fps {mean(f):5.1f} (min {min(f) if f else 0:4.1f}, n={len(f)}) game {mean(d['game']):5.1f}ms player {mean(d['pl']):5.1f}ms BE wall {mean(d['be']):5.1f} cpu {mean(d['becpu']):5.1f} draws {mean(d['draws']):4.0f} gpu {mean(d['gpu']):5.1f} hitches {d['hitch']} turn {mean(d['tc']):5.1f}ms {'rungs:'+','.join(sorted(set(d['rungs']))) if d['rungs'] else ''}")
        h=d['hist']
        if h:
            rec=d['rec']
            print(f"{'':24s} feel: {d['feelt']:.0f} s in play; interval median {pct(h,500)*MS:.1f} p95 {pct(h,950)*MS:.1f} p99 {pct(h,990)*MS:.1f} worst {max(h)*MS:.1f} ms; missed refreshes {d['missed']} (longest run {d['run']}); under 55 fps {d['slow']/1000:.1f} s; hitches {d['fh']}, recovery mean {mean(rec):.0f} ms worst {d['recw']} ms ({len(rec)} recovered)")
        if d['sim']:
            e=d['ex']
            ex=f"; exact clock: turns ahead {e['ahead']}, owed at most {e['owed']}, dropped {e['dropped']}, late skips not taken {e['denied']}" if e['n'] else ''
            print(f"{'':24s} sim: {mean(d['sim']):.2f} % of real time (fastest window {max(d['sim']):.2f} %), worst second {min(d['simworst']):.2f} %, windows with a second under 95 %: {sum(1 for v in d['simworst'] if v<95)} of {len(d['simworst'])}{ex}")
