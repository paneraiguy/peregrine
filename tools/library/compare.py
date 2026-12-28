#!/usr/bin/env python3
"""Flag body lines missing after normalisation from every cited HTML, XML or PDF source.
Usage: python3 tools/library/compare.py CACHE_DIR 5     (5 = differing lines to show per article; needs curl and pdftotext)
Pages that build their text with scripts, and the original CC0 cards, can't be compared this way."""
import re,sys,os,html,glob,hashlib,subprocess,concurrent.futures as cf,collections
R=os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))),'library/sd/library'); C=sys.argv[1] if len(sys.argv)==3 else sys.exit(__doc__); os.makedirs(C,exist_ok=True)
def norm(t):
    t=html.unescape(t).lower()
    for a,b in (('’',"'"),('‘',"'"),('“','"'),('”','"'),('–','-'),('—','-'),('\u00a0',' '),('…','...'),('•',' '),('°',' ')): t=t.replace(a,b)
    return re.sub(r'[^a-z0-9%./£]+',' ',t).strip()
def fetch(u):
    p=C+'/'+hashlib.md5(u.encode()).hexdigest()
    b = b''
    if os.path.isfile(p):
        with open(p, 'rb') as cached:
            b = cached.read()
    # The NPS site sometimes returns a server error for compressed requests.
    # Ignore its old cached error page and never cache failed downloads.
    if not b or b'<title>Temporary Server Error' in b[:2048]:
        for flags in (['--compressed'], []):
            result = subprocess.run(['curl', '-fsSL', *flags, '-m', '25', '-A',
                                     'Mozilla/5.0 (compatible; library-check)', u], capture_output=True)
            if (result.returncode == 0 and result.stdout
                    and b'<title>Temporary Server Error' not in result.stdout[:2048]):
                b = result.stdout
                with open(p, 'wb') as cached:
                    cached.write(b)
                break
        else:
            return ''
    if b[:4]==b'%PDF':
        r=subprocess.run(['pdftotext','-layout',p,'-'],capture_output=True); return norm(r.stdout.decode('utf8','ignore'))
    t=b.decode('utf8','ignore'); t=re.sub(r'(?s)<(script|style)\b.*?</\1>',' ',t); t=re.sub(r'</?(b|i|em|strong|a|span|abbr|sup|sub)\b[^>]*>','',t); return norm(re.sub(r'<[^>]+>',' ',t))
arts=[]
for f in sorted(glob.glob(R+'/*/*.txt')):
    with open(f, encoding='utf8') as article:
        body, _, src = article.read().partition('## Source')
    urls = re.findall(r'https?://\S+', src)
    # Licence notices are not evidence for an instruction.
    sources = [u for u in urls if not u.startswith(('https://creativecommons.org/',
               'https://www.nationalarchives.gov.uk/doc/open-government-licence/'))]
    arts.append((f[len(R)+1:],body,sources,src))
urls=sorted({u.rstrip('.,)') for a in arts for u in a[2]})
with cf.ThreadPoolExecutor(10) as ex: pages=dict(zip(urls,ex.map(fetch,urls)))
tot=miss=0; bad=[]
for n,body,us,src in arts:
    if 'Original reference text under CC0' in src or 'Creative Commons Zero' in src: continue
    evidence = [pages[u.rstrip('.,)')] for u in us]
    hay = ' '.join(evidence)
    lines=[re.sub(r'^(#+ |- |! |\d+\. )','',l).strip() for l in body.splitlines() if l.strip()][1:]
    m=[]
    for l in lines:
        q=norm(l)
        if not q: continue
        tot+=1
        # The overlap score only describes differences. It cannot prove that
        # a whole line occurs in one source or in the correct order.
        if any(q in page for page in evidence): continue
        w=q.split(); g=[' '.join(w[i:i+4]) for i in range(max(1,len(w)-3))]; hit=sum(x in hay for x in g)/len(g)
        m.append((hit,l))
    miss+=len(m)
    if m: bad.append((n,len(m),len(lines),len(hay),m))
print('articles',len(arts),'pages',len(urls),'empty pages',[u for u in urls if len(pages[u])<500])
print('lines checked',tot,'not found after normalisation',miss)
for n,k,t,h,m in sorted(bad,key=lambda x:-x[1]):
    print(f'\n{n}: {k}/{t} (source {h})'); [print(f'   {x:.2f} {l[:150]}') for x,l in m[:int(sys.argv[2])]]
