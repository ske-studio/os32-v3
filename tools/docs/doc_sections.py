#!/usr/bin/env python3
"""設計書 (Markdown) から、指定した節だけを抜き出す。
使い方: doc_sections.py FILE 5 7 [--row G3] [--no-refs]
 節は番号 (5、10-2) か見出しの一部。「確定」「決定」「追記」の節はいつも付ける。
 抜いた節の本文が指す同じ文書の §番号も 1 段だけ足す (--no-refs で止める)。
 --row KEY を付けると、表の行は KEY を含む行 (と見出しの行) だけにする。"""
import re,sys
args=[a for a in sys.argv[1:] if not a.startswith('--')]; row=None
if '--row' in sys.argv: row=sys.argv[sys.argv.index('--row')+1]; args.remove(row)
path,want=args[0],args[1:]
lines=open(path,encoding='utf-8').read().split('\n')
heads=[];fence=False
for i,l in enumerate(lines):
    if l.startswith('```'): fence=not fence
    m=None if fence else re.match(r'(#{1,6})\s+(.*)',l)
    if m:
        n=re.match(r'§?\s*(\d+(?:-\d+)*)',m.group(2)); heads.append((i,len(m.group(1)),m.group(2),n.group(1) if n else None))
def span(k):
    i,lv,_,_=heads[k]
    for j,l2,_,_ in heads[k+1:]:
        if l2<=lv: return i,j
    return i,len(lines)
def find(w): return [k for k,h in enumerate(heads) if h[3]==w] or ([] if re.fullmatch(r'\d+(-\d+)*',w) else [k for k,h in enumerate(heads) if w in h[2]])
pick={};miss=[]
for w in want:
    f=find(w); miss+=[] if f else [w]
    for k in f: pick[k]='指定'
for k,h in enumerate(heads):
    if re.search('確定|決定|追記',h[2]) and h[1]>1: pick.setdefault(k,'いつも')
if '--no-refs' not in sys.argv:
    for k in [k for k,v in pick.items() if v=='指定']:
        a,b=span(k)
        # 「X.md §3」「設計 GF §3」のように別の文書を指す物は除く
        for m in re.finditer(r'(\S*)\s?§(\d+(?:-\d+)?)','\n'.join(lines[a:b])):
            if re.search(r'\.md\)?$|DESIGN|\]\($|\)$|[A-Z]{3,}$',m.group(1)): continue
            for q in find(m.group(2)): pick.setdefault(q,'参照')
keep=[None]*len(lines)
for k,v in pick.items():
    a,b=span(k)
    for i in range(a,b): keep[i]=keep[i] or v
out=['<!-- %s から抜粋。全文 %d 行 -->'%(path,len(lines)),lines[0]]
prev=True
for i,l in enumerate(lines):
    if keep[i]:
        if row and l.startswith('|') and not re.match(r'\|[-: |]+\|?$',l) and row not in l and not (i+1<len(lines) and re.match(r'\|[-: |]+\|?$',lines[i+1])): continue
        if not prev: out.append('\n…')
        out.append(l); prev=True
    else: prev=False
print('\n'.join(out))
full=len('\n'.join(lines).encode()); got=len('\n'.join(out).encode())
print('%s: %d → %d B (%d%%)、節: %s%s'%(path.split('/')[-1],full,got,100*got//full,'、'.join('%s[%s]'%(heads[k][2][:24],v) for k,v in sorted(pick.items())),'、見つからない: '+' '.join(miss) if miss else ''),file=sys.stderr)
